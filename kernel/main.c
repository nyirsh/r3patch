/*
 * r3patch kernel plugin - lv2 glue.
 *
 * Loaded by Cobra 8.5 (or Mamba) from /dev_hdd0/boot_plugins_kernel.txt,
 * once /dev_hdd0 is mounted and VSH has started. rk_main runs once, hooks
 * two lv2 functions and returns; the blob stays resident.
 *
 *   load_process  each process start. A game's EBOOT
 *                 (/dev_hdd0/game/<ID>/... or /dev_bdvd/PS3_GAME/...) makes
 *                 that title the running one; VSH starting again means the
 *                 game has exited.
 *   open_path     each path lv2 resolves. While a game with a
 *                 /dev_hdd0/rePatch/<ID> folder runs, a file in its USRDIR
 *                 (HDD, and the disc if the disc is that game) is replaced
 *                 by the same path under the rePatch folder, if that file
 *                 exists. Nothing else is touched.
 *
 * Supported kernel: 4.91-4.93 CEX (Cobra 8.5 sources give the same offsets
 * for all three). The kernel's TOC and the first instruction of each
 * function we use are checked before anything is written; on any mismatch
 * the plugin does nothing (and, for the fs functions, writes no log).
 *
 * Control: /dev_hdd0/tmp/r3patch_off present at boot -> do nothing.
 * Log:     /dev_hdd0/tmp/r3patch.log, by build (make DEBUG=n):
 *   0  none: the file isn't touched (release)
 *   1  start-up, each launch and exit, the first redirects of each launch
 *   2  as 1, plus every path open_path sees, from any process, redirected
 *      or not. Slows file access, and the log grows for as long as the
 *      console runs.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "kcore.h"
#include "../src/sfo.h"

#ifndef RK_VERSION
#define RK_VERSION  "dev"  /* the Makefile passes ../VERSION */
#endif

#ifndef RK_DEBUG
#define RK_DEBUG 0
#endif

#define MKA(x)      (0x8000000000000000ULL | (uint64_t)(x))

/* lv2 4.93 CEX (Cobra 8.5 lv2/include/lv2/symbols.h, FIRMWARE_CEX) */
#define K_TOC               0x34FBB0
#define K_LOAD_PROCESS      0x5004
#define K_OPEN_PATH         0x297638
#define K_FS_OPEN           0x297900
#define K_FS_CLOSE          0x297768
#define K_FS_READ           0x2978A4
#define K_FS_WRITE          0x297810
#define K_FS_STAT           0x29711C
/* lv2 mutexes (Mamba lv2/include/lv2/symbols_482C-489C.h, same table) */
#define K_MUTEX_CREATE      0x1363C
#define K_MUTEX_LOCK        0x135CC
#define K_MUTEX_UNLOCK      0x135C4
#define SYNC_PRIORITY       0x02
#define SYNC_NOT_RECURSIVE  0x20

#define O_RDONLY  000000
#define O_WRONLY  000001
#define O_CREAT   000100
#define O_TRUNC   001000
#define O_APPEND  002000
#define S_IFMT    0170000
#define S_IFDIR   0040000
#define S_IFREG   0100000

#define LOG_PATH  "/dev_hdd0/tmp/r3patch.log"
#define OFF_PATH  "/dev_hdd0/tmp/r3patch_off"
#define LOG_REDIRECTS 32   /* redirects logged per launch; then only counted */
#define N_BUFS    8        /* rotating buffers for redirected paths          */
#define BUF_LEN   512      /* a longer redirected path isn't redirected      */
#define LOG_WAIT  1000000  /* us a line waits for the log before it's dropped */

/* --- calling lv2 -------------------------------------------------------- */

typedef struct { uint64_t addr, toc; } fdesc_t;

static fdesc_t f_open, f_close, f_read, f_write, f_stat;

typedef int (*open_fn)(const char *, int, int *, int, void *, uint64_t);
typedef int (*close_fn)(int);
typedef int (*rw_fn)(int, void *, uint64_t, uint64_t *);
typedef int (*stat_fn)(const char *, void *);

#define k_open(p, fl, fd)     ((open_fn)(void *)&f_open)((p), (fl), (fd), 0666, NULL, 0)
#define k_close(fd)           ((close_fn)(void *)&f_close)(fd)
#define k_read(fd, b, n, r)   ((rw_fn)(void *)&f_read)((fd), (b), (n), (r))
#define k_write(fd, b, n, r)  ((rw_fn)(void *)&f_write)((fd), (void *)(b), (n), (r))
#define k_stat(p, st)         ((stat_fn)(void *)&f_stat)((p), (st))

static void fdesc(fdesc_t *f, uint64_t sym)
{
	f->addr = MKA(sym);
	f->toc = MKA(K_TOC);
}

/* gcc may emit calls to these even with -ffreestanding */
void *memcpy(void *d, const void *s, size_t n)
{
	char *dp = d; const char *sp = s;
	while (n--) *dp++ = *sp++;
	return d;
}

void *memset(void *d, int c, size_t n)
{
	char *dp = d;
	while (n--) *dp++ = (char)c;
	return d;
}

/* 1 = directory, 0 = regular file, -1 = missing or other */
static int path_kind(const char *path)
{
	/* CellFsStat is 0x34 bytes packed; st_mode (u32) first */
	uint64_t st[8];
	if (k_stat(path, st) != 0) return -1;
	uint32_t mode = (uint32_t)(st[0] >> 32);
	if ((mode & S_IFMT) == S_IFDIR) return 1;
	if ((mode & S_IFMT) == S_IFREG) return 0;
	return -1;
}

/* --- log ------------------------------------------------------------------ */

#if RK_DEBUG

typedef struct { char b[512]; unsigned n; } line_t;

static void put(line_t *l, char c) { if (l->n < sizeof(l->b)) l->b[l->n++] = c; }

static void put_u(line_t *l, uint64_t v, unsigned base)
{
	char tmp[21];
	int i = 0;
	do { tmp[i++] = "0123456789abcdef"[v % base]; v /= base; } while (v);
	while (i) put(l, tmp[--i]);
}

/* One writer at a time: an lv2 mutex, so a thread logging while another
 * writes sleeps until it's done (DEBUG=2 logs from many threads at once).
 * A line waits at most LOG_WAIT, so a lock that's never released can't hang
 * lv2; then, or without the mutex (its functions didn't match), a line that
 * finds the log busy is dropped and counted in the next one. */
typedef int (*mtx_create_fn)(void **, uint32_t, uint32_t);
typedef int (*mtx_lock_fn)(void *, uint64_t);
typedef int (*mtx_unlock_fn)(void *);
static fdesc_t f_mtx_create, f_mtx_lock, f_mtx_unlock;
static void *log_mtx;
static volatile uint32_t log_busy, log_dropped;

static int log_lock(void)
{
	if (log_mtx)
		return ((mtx_lock_fn)(void *)&f_mtx_lock)(log_mtx, LOG_WAIT) == 0;
	return !__sync_lock_test_and_set(&log_busy, 1);
}

static void log_unlock(void)
{
	if (log_mtx)
		((mtx_unlock_fn)(void *)&f_mtx_unlock)(log_mtx);
	else
		__sync_lock_release(&log_busy);
}

/* Create the mutex if lv2's mutex functions are the expected ones. */
static int log_init(void)
{
	static const struct { uint64_t sym; uint32_t insn; } entry[] = {
		{ K_MUTEX_CREATE, 0x2F850020u },  /* cmpwi cr7,r5,0x20      */
		{ K_MUTEX_LOCK,   0x38A00000u },  /* li r5,0 (then lock_ex) */
		{ K_MUTEX_UNLOCK, 0x48009CD4u },  /* b mutex_unlock's body  */
	};
	for (unsigned i = 0; i < sizeof(entry) / sizeof(entry[0]); i++)
		if (*(volatile uint32_t *)MKA(entry[i].sym) != entry[i].insn)
			return -1;
	fdesc(&f_mtx_create, K_MUTEX_CREATE);
	fdesc(&f_mtx_lock, K_MUTEX_LOCK);
	fdesc(&f_mtx_unlock, K_MUTEX_UNLOCK);
	void *m = NULL;
	if (((mtx_create_fn)(void *)&f_mtx_create)(&m, SYNC_PRIORITY, SYNC_NOT_RECURSIVE) != 0 || !m)
		return -2;
	log_mtx = m;
	return 0;
}

/* %s %d %u %x %lx %c; opens, appends, closes (no fd is kept). The line is
 * static, not on the kernel stack, which is small inside open_path. */
static line_t   log_line;

static void klog(const char *fmt, ...)
{
	line_t *lp = &log_line;
	va_list ap;
	int fd;
	uint64_t done;

	if (!log_lock()) {
		__sync_fetch_and_add(&log_dropped, 1);
		return;
	}
#define l (*lp)
	l.n = 0;
	uint32_t dropped = __sync_lock_test_and_set(&log_dropped, 0);
	if (dropped) {
		const char *m = "(";
		while (*m) put(&l, *m++);
		put_u(&l, dropped, 10);
		m = " line(s) dropped: the log stayed busy)\n";
		while (*m) put(&l, *m++);
	}
	va_start(ap, fmt);
	for (; *fmt; fmt++) {
		if (*fmt != '%') { put(&l, *fmt); continue; }
		int lng = 0;
		if (fmt[1] == 'l') { lng = 1; fmt++; }
		switch (*++fmt) {
		case 's': {
			const char *s = va_arg(ap, const char *);
			if (!s) s = "(null)";
			while (*s) put(&l, *s++);
			break;
		}
		case 'd': {
			int64_t v = lng ? va_arg(ap, int64_t) : va_arg(ap, int);
			if (v < 0) { put(&l, '-'); v = -v; }
			put_u(&l, (uint64_t)v, 10);
			break;
		}
		case 'u': put_u(&l, lng ? va_arg(ap, uint64_t) : va_arg(ap, unsigned), 10); break;
		case 'x': put_u(&l, lng ? va_arg(ap, uint64_t) : va_arg(ap, unsigned), 16); break;
		case 'c': put(&l, (char)va_arg(ap, int)); break;
		case 0: fmt--; break;
		default: put(&l, *fmt); break;
		}
	}
	va_end(ap);

	if (k_open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, &fd) == 0) {
		k_write(fd, l.b, l.n, &done);
		k_close(fd);
	}
#undef l
	log_unlock();
}
#else
/* Release: no log at all. An empty function rather than a macro, so the
 * arguments still count as used; the calls compile to nothing. */
static inline __attribute__((format(printf, 1, 2))) void klog(const char *fmt, ...)
{
	(void)fmt;
}
#endif

/* --- running title -------------------------------------------------------- */

static rk_state_t g;
static volatile uint32_t g_redirects;
static uint8_t  sfo_buf[4096];
static char     bufs[N_BUFS][BUF_LEN];
static volatile uint32_t buf_next;

static inline void sync_mem(void) { __asm__ volatile("sync" ::: "memory"); }

/* TITLE_ID of the disc in /dev_bdvd (or webMAN's mounted folder/ISO). */
static int disc_title(char id[10])
{
	int fd;
	uint64_t got = 0;
	id[0] = 0;
	if (k_open(RK_DISC_SFO, O_RDONLY, &fd) != 0) return -1;
	int ret = k_read(fd, sfo_buf, sizeof(sfo_buf), &got);
	k_close(fd);
	if (ret != 0) return -1;
	if (r3p_sfo_get_string(sfo_buf, (size_t)got, "TITLE_ID", id, 10) != 0 ||
	    !rk_title_id_valid(id)) {
		id[0] = 0;
		return -1;
	}
	return 0;
}

/* load_process(process, fd, path, ...): a[2] is the path */
void rk_on_load_process(uint64_t *a)
{
	const char *path = (const char *)a[2];
	char id[10], did[10], dir[64];
	rk_launch_t kind = rk_classify_launch(path, id);

	if (kind == RK_LAUNCH_OTHER) return;

	if (kind == RK_LAUNCH_VSH) {
		if (g.active)
			klog("%s exited: %u file(s) redirected\n", g.id, g_redirects);
		g.active = 0;
		sync_mem();
		return;
	}

	g.active = 0;
	sync_mem();

	int have_disc = disc_title(did) == 0;
	if (kind == RK_LAUNCH_DISC) {
		if (!have_disc) {
			klog("launch %s: no TITLE_ID in %s\n", path, RK_DISC_SFO);
			return;
		}
		for (int i = 0; i < 10; i++) id[i] = did[i];
	}
	int disc = have_disc && rk_streq(did, id);

	rk_state_set(&g, id, disc);
	g_redirects = 0;
	int has = rk_title_dir(id, dir, sizeof(dir)) == 0 && path_kind(dir) == 1;

	klog("launch %s (%s): %s%s\n", id, path,
	     has ? "rePatch folder found" : "no rePatch folder",
	     has ? (disc ? ", HDD + disc" : ", HDD") : "");
	if (has) {
		sync_mem();
		g.active = 1;
	}
}

/* The redirect for path, in one of bufs, or NULL to leave it alone. */
static const char *redirect(const char *path)
{
	if (!g.active) return NULL;
	if (!rk_rest(&g, path)) return NULL; /* not in the game's USRDIR: no slot taken */

	uint32_t slot = __sync_fetch_and_add(&buf_next, 1) % N_BUFS;
	char *out = bufs[slot];

	if (!rk_candidate(&g, path, out, BUF_LEN)) {
		klog("  too long to redirect: %s\n", path);
		return NULL;
	}
	if (path_kind(out) != 0) return NULL; /* only existing regular files */
	return out;
}

/* open_path(path, mode): a[0] is the path */
void rk_on_open_path(uint64_t *a)
{
	const char *path = (const char *)a[0];
	const char *to = redirect(path);

	if (to) a[0] = (uint64_t)to;
#if RK_DEBUG >= 2
	/* Every path, but not the log's own: writing a line opens it. */
	if (path && !rk_streq(path[0] == '/' && path[1] == '/' ? path + 1 : path, LOG_PATH)) {
		if (to) klog("  %s -> %s\n", path, to);
		else    klog("  %s\n", path);
	}
	if (to) __sync_add_and_fetch(&g_redirects, 1);
#else
	if (!to) return;
	uint32_t n = __sync_add_and_fetch(&g_redirects, 1);
	if (n <= LOG_REDIRECTS)
		klog("  -> %s\n", to);
	else if (n == LOG_REDIRECTS + 1)
		klog("  (further redirects counted, not logged)\n");
#endif
}

/* --- hooking -------------------------------------------------------------- */

extern uint32_t rk_open_path_stub[], rk_open_path_orig[];
extern uint64_t rk_open_path_toc;
extern uint32_t rk_load_process_stub[], rk_load_process_orig[];
extern uint64_t rk_load_process_toc;

typedef struct {
	const char *name;
	uint64_t    func;      /* kernel address of F                  */
	uint32_t   *stub;
	uint32_t   *orig;      /* 2 instruction slots                  */
	uint64_t   *toc;
	uint32_t    first;     /* F's first instruction as found       */
	uint32_t    ins[3];    /* orig[0], orig[1], the jump at F      */
} hook_t;

static void flush(void *p, size_t n)
{
	uint64_t a = (uint64_t)p & ~127ULL, e = (uint64_t)p + n;
	for (; a < e; a += 128)
		__asm__ volatile("dcbst 0,%0\n\tsync\n\ticbi 0,%0\n\tisync"
		                 :: "r"(a) : "memory");
}

static int plan(hook_t *h)
{
	h->first = *(volatile uint32_t *)h->func;
	if (!rk_relocate_first(h->first, h->func, (uint64_t)&h->orig[0], &h->ins[0]))
		return -1;
	if (!rk_make_b((uint64_t)&h->orig[1], h->func + 4, 0, &h->ins[1]))
		return -2;
	if (!rk_make_b(h->func, (uint64_t)h->stub, 0, &h->ins[2]))
		return -3;
	if (h->first == h->ins[2])
		return -4; /* already ours: loaded twice */
	return 0;
}

static void apply(hook_t *h, uint64_t our_toc)
{
	*h->toc = our_toc;
	h->orig[0] = h->ins[0];
	h->orig[1] = h->ins[1];
	flush(h->orig, 16);
	sync_mem();
	*(volatile uint32_t *)h->func = h->ins[2]; /* one aligned store */
	flush((void *)h->func, 4);
}

/* --- entry ---------------------------------------------------------------- */

int rk_main(uint64_t kernel_toc)
{
	uint64_t our_toc;
	__asm__ volatile("mr %0, 2" : "=r"(our_toc));

	/* Only a 4.9x CEX kernel: its TOC, and the exact first instruction of
	 * each fs function we call (read from a 4.93 CEX console). */
	if (kernel_toc != MKA(K_TOC)) return -1;
	static const struct { uint64_t sym; uint32_t insn; } fs_entry[] = {
		{ K_FS_OPEN,  0xF821FF51u },  /* stdu r1,-0xb0(r1) */
		{ K_FS_CLOSE, 0xF821FF61u },  /* stdu r1,-0xa0(r1) */
		{ K_FS_READ,  0x2C260000u },  /* cmpdi r6,0        */
		{ K_FS_WRITE, 0xF821FF51u },
		{ K_FS_STAT,  0xF821FF61u },
	};
	for (unsigned i = 0; i < sizeof(fs_entry) / sizeof(fs_entry[0]); i++)
		if (*(volatile uint32_t *)MKA(fs_entry[i].sym) != fs_entry[i].insn)
			return -2 - (int)i;

	fdesc(&f_open, K_FS_OPEN);
	fdesc(&f_close, K_FS_CLOSE);
	fdesc(&f_read, K_FS_READ);
	fdesc(&f_write, K_FS_WRITE);
	fdesc(&f_stat, K_FS_STAT);

#if RK_DEBUG
	int fd;
	if (k_open(LOG_PATH, O_WRONLY | O_CREAT | O_TRUNC, &fd) == 0)
		k_close(fd);
	int mtx = log_init();
#endif
	klog("r3patch %s (debug %d) at %lx (toc %lx)\n", RK_VERSION, RK_DEBUG,
	     (uint64_t)&rk_main, our_toc);
#if RK_DEBUG
	if (mtx != 0)
		klog("log mutex unavailable (%d): busy lines are dropped\n", mtx);
#endif

	if (path_kind(OFF_PATH) >= 0) {
		klog("%s present: disabled\n", OFF_PATH);
		return 0;
	}

	hook_t hooks[2] = {
		{ "open_path", MKA(K_OPEN_PATH), rk_open_path_stub, rk_open_path_orig,
		  &rk_open_path_toc, 0, {0} },
		{ "load_process", MKA(K_LOAD_PROCESS), rk_load_process_stub,
		  rk_load_process_orig, &rk_load_process_toc, 0, {0} },
	};

	for (int i = 0; i < 2; i++) {
		int r = plan(&hooks[i]);
		klog("%s: first insn %x (%s), plan %d\n", hooks[i].name, hooks[i].first,
		     (hooks[i].first >> 26) == 18 ? "already hooked, chaining" : "original", r);
		if (r != 0) {
			klog("not hooking anything\n");
			return -3;
		}
	}
	for (int i = 0; i < 2; i++)
		apply(&hooks[i], our_toc);

	klog("hooks installed; waiting for a game\n");
	return 0;
}
