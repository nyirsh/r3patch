/*
 * r3patch - apply / remove the redirections for one title.
 * See repatch_map.h for the layout and the two mapping modes.
 */
#include "repatch_map.h"
#include "lv2_syscall.h"

/* --- tiny string helpers (no libc) --------------------------------------- */

static size_t s_len(const char *s)
{
	size_t n = 0;
	while (s[n]) n++;
	return n;
}

static int s_eq(const char *a, const char *b)
{
	while (*a && *a == *b) a++, b++;
	return *a == *b;
}

/* Append src to dst (current length *len, capacity cap). -1 on overflow. */
static int s_cat(char *dst, size_t *len, size_t cap, const char *src)
{
	size_t n = s_len(src);
	if (*len + n + 1 > cap) return -1;
	for (size_t i = 0; i < n; i++) dst[*len + i] = src[i];
	*len += n;
	dst[*len] = 0;
	return 0;
}

/* --- fs helpers ----------------------------------------------------------- */

int r3p_fs_is_dir(const char *path)
{
	uint8_t st[R3P_STAT_BUF];
	if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_STAT, R3P_PTR(path), R3P_PTR(st),
	                           0, 0, 0, 0)) != 0)
		return -1;
	/* st_mode is a big-endian u32 at offset 0 on the PS3. Read it bytewise
	 * so the host test (little-endian) sees the same layout. */
	uint32_t mode = ((uint32_t)st[0] << 24) | ((uint32_t)st[1] << 16) |
	                ((uint32_t)st[2] << 8) | st[3];
	if ((mode & R3P_S_IFMT) == R3P_S_IFDIR) return 1;
	if ((mode & R3P_S_IFMT) == R3P_S_IFREG) return 0;
	return -1; /* symlink or other: ignored */
}

/* --- recording ------------------------------------------------------------ */

static int rec_push(r3p_title_t *t, const char *oldpath)
{
	size_t n = s_len(oldpath) + 1;
	if (!t->rec || t->rec_used + n > t->rec_cap) return -1;
	for (size_t i = 0; i < n; i++) t->rec[t->rec_used + i] = oldpath[i];
	t->rec_used += n;
	return 0;
}

static void rec_pop(r3p_title_t *t, const char *oldpath)
{
	t->rec_used -= s_len(oldpath) + 1;
}

/* Record first, so a mapping that could not be recorded is never added. */
static int map_one(r3p_title_t *t, const char *oldpath, const char *newpath,
                   uint32_t flags)
{
	if (rec_push(t, oldpath) != 0) {
		t->skipped++;
		return 0; /* out of tracking space: skip this file, keep going */
	}
	int32_t ret = r3p_map_path(oldpath, newpath, flags);
	if (ret != 0) {
		rec_pop(t, oldpath);
		t->skipped++;
		t->last_err = ret;
		return -1; /* map table full or map_path unavailable: stop */
	}
	t->count++;
	return 0;
}

/* --- sources -------------------------------------------------------------- */

static int src_prefix(uint32_t src, const char *id, char *out, size_t cap)
{
	size_t len = 0;
	out[0] = 0;
	if (src == R3P_SRC_HDD)
		return (s_cat(out, &len, cap, "/dev_hdd0/game/") ||
		        s_cat(out, &len, cap, id) ||
		        s_cat(out, &len, cap, "/USRDIR")) ? -1 : 0;
	if (src == R3P_SRC_DISC)
		return s_cat(out, &len, cap, "/dev_bdvd/PS3_GAME/USRDIR");
	return -1;
}

static const uint32_t all_sources[] = { R3P_SRC_HDD, R3P_SRC_DISC };
#define N_SOURCES (sizeof(all_sources) / sizeof(all_sources[0]))

/* --- per-file walk -------------------------------------------------------- */

typedef struct {
	r3p_title_t *t;
	uint32_t     flags;
	uint32_t     sources;
	char         path[R3P_PATH_MAX]; /* absolute path inside rePatch/<ID> */
	size_t       path_len;
	size_t       base_len;           /* length of "/dev_hdd0/rePatch/<ID>" */
	int          stop;
} walk_t;

static void map_file(walk_t *w)
{
	const char *rel = w->path + w->base_len; /* starts with '/' */

	for (size_t i = 0; i < N_SOURCES && !w->stop; i++) {
		if (!(w->sources & all_sources[i])) continue;

		char old[R3P_PATH_MAX];
		size_t len;
		if (src_prefix(all_sources[i], w->t->title_id, old, sizeof(old)) != 0)
			continue;
		len = s_len(old);
		if (s_cat(old, &len, sizeof(old), rel) != 0) {
			w->t->skipped++;
			continue;
		}
		if (map_one(w->t, old, w->path, w->flags) != 0)
			w->stop = 1;
	}
}

static void walk_dir(walk_t *w, int depth)
{
	int32_t fd = -1;
	r3p_dirent_t ent;
	uint64_t nread = 0;

	if (depth > R3P_MAX_DEPTH) return;
	if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_OPENDIR, R3P_PTR(w->path), R3P_PTR(&fd),
	                           0, 0, 0, 0)) != 0)
		return;

	while (!w->stop) {
		nread = 0;
		if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_READDIR, (uint64_t)(uint32_t)fd,
		                           R3P_PTR(&ent), R3P_PTR(&nread), 0, 0, 0)) != 0 ||
		    nread == 0)
			break;

		ent.d_name[sizeof(ent.d_name) - 1] = 0;
		if (s_eq(ent.d_name, ".") || s_eq(ent.d_name, "..")) continue;

		size_t saved = w->path_len;
		if (s_cat(w->path, &w->path_len, sizeof(w->path), "/") != 0 ||
		    s_cat(w->path, &w->path_len, sizeof(w->path), ent.d_name) != 0) {
			w->path_len = saved;
			w->path[saved] = 0;
			w->t->skipped++;
			continue;
		}

		int d = r3p_fs_is_dir(w->path);
		if (d == 1)      walk_dir(w, depth + 1);
		else if (d == 0) map_file(w);

		w->path_len = saved;
		w->path[saved] = 0;
	}

	r3p_syscall(R3P_SC_FS_CLOSEDIR, (uint64_t)(uint32_t)fd, 0, 0, 0, 0, 0);
}

static int dir_has_entries(const char *path)
{
	int32_t fd = -1;
	r3p_dirent_t ent;
	uint64_t nread;
	int found = 0;

	if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_OPENDIR, R3P_PTR(path), R3P_PTR(&fd),
	                           0, 0, 0, 0)) != 0)
		return 0;
	while (!found) {
		nread = 0;
		if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_READDIR, (uint64_t)(uint32_t)fd,
		                           R3P_PTR(&ent), R3P_PTR(&nread), 0, 0, 0)) != 0 ||
		    nread == 0)
			break;
		ent.d_name[sizeof(ent.d_name) - 1] = 0;
		found = !s_eq(ent.d_name, ".") && !s_eq(ent.d_name, "..");
	}
	r3p_syscall(R3P_SC_FS_CLOSEDIR, (uint64_t)(uint32_t)fd, 0, 0, 0, 0, 0);
	return found;
}

/* --- public --------------------------------------------------------------- */

void r3p_title_init(r3p_title_t *t, char *rec_buf, size_t rec_cap)
{
	t->title_id[0] = 0;
	t->mode = R3P_MAP_NONE;
	t->count = t->skipped = 0;
	t->last_err = 0;
	t->rec = rec_buf;
	t->rec_cap = rec_cap;
	t->rec_used = 0;
}

int r3p_title_id_valid(const char *id)
{
	if (!id) return 0;
	for (int i = 0; i < 9; i++) {
		char c = id[i];
		if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return 0;
	}
	return id[9] == 0;
}

void r3p_title_remove(r3p_title_t *t)
{
	size_t off = 0;
	while (off < t->rec_used) {
		const char *old = t->rec + off;
		r3p_unmap_path(old);
		off += s_len(old) + 1;
	}
	t->rec_used = 0;
	t->count = 0;
	t->mode = R3P_MAP_NONE;
	t->title_id[0] = 0;
}

int r3p_title_apply(r3p_title_t *t, const char *title_id, r3p_map_mode_t mode,
                    uint32_t map_flags, uint32_t sources)
{
	if (!t || !r3p_title_id_valid(title_id)) return -1;
	if (mode != R3P_MAP_PARTIAL && mode != R3P_MAP_PER_FILE) return -1;

	r3p_title_remove(t);
	t->skipped = 0;
	t->last_err = 0;
	for (int i = 0; i < 10; i++) t->title_id[i] = title_id[i];
	t->mode = mode;

	walk_t w;
	w.t = t;
	w.flags = map_flags;
	w.sources = sources;
	w.stop = 0;
	w.path_len = 0;
	w.path[0] = 0;
	if (s_cat(w.path, &w.path_len, sizeof(w.path), R3P_ROOT "/") != 0 ||
	    s_cat(w.path, &w.path_len, sizeof(w.path), title_id) != 0)
		return -1;
	w.base_len = w.path_len;

	if (r3p_fs_is_dir(w.path) != 1)
		return 0; /* no rePatch folder for this title */

	if (mode == R3P_MAP_PER_FILE) {
		walk_dir(&w, 0);
		return (int)t->count;
	}

	/* An empty folder would cost a map slot and a stat on every open
	 * under the source, for nothing. */
	if (!dir_has_entries(w.path))
		return 0;

	/* Partial: "<src>/" -> "//dev_hdd0/rePatch/<ID>/". The trailing slashes
	 * stop the prefix match from hitting e.g. "USRDIR2", and leave the
	 * USRDIR directory itself unredirected. */
	char target[R3P_PATH_MAX];
	size_t tlen = 0;
	target[0] = 0;
	if (s_cat(target, &tlen, sizeof(target), "/") != 0 ||
	    s_cat(target, &tlen, sizeof(target), w.path) != 0 ||
	    s_cat(target, &tlen, sizeof(target), "/") != 0)
		return -1;

	for (size_t i = 0; i < N_SOURCES; i++) {
		if (!(sources & all_sources[i])) continue;
		char old[R3P_PATH_MAX];
		size_t olen;
		if (src_prefix(all_sources[i], title_id, old, sizeof(old)) != 0) continue;
		olen = s_len(old);
		if (s_cat(old, &olen, sizeof(old), "/") != 0) continue;
		if (map_one(t, old, target, map_flags) != 0) break;
	}
	return (int)t->count;
}
