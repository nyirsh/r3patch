/*
 * Host-side mock of the lv2 syscalls used by src/payload_detect.c.
 *
 * Models the map_path behaviour of each payload as read from its source:
 *   Cobra 8.5 / Mamba: fixed table, highest slot wins, "//" targets fall
 *                      back to the original path when the target is missing.
 *   HEN:               list, oldest entry wins, no "//" fallback.
 * Mapping is applied to every path syscall (open, mkdir, unlink, rmdir), the
 * worst case, so the test also catches cleanup done in the wrong order.
 *
 * Filesystem calls go to a real temp directory on the host.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mock_lv2.h"
#include "../src/lv2_syscall.h"

#define MAX_MAPS     32
#define PATH_LEN     1024
#define EKRESOURCE   ((int32_t)0x80010011)

mock_config_t mock;

static struct { char old[PATH_LEN]; char new_[PATH_LEN]; int used; } maps[MAX_MAPS];
static char host_root[PATH_LEN];
static int  capacity = MAX_MAPS;
static DIR *dirs[64];

void mock_reset(const char *root, mock_config_t cfg)
{
	memset(maps, 0, sizeof(maps));
	snprintf(host_root, sizeof(host_root), "%s", root);
	mock = cfg;
	capacity = MAX_MAPS;
}

void mock_set_capacity(int n) { capacity = n < MAX_MAPS ? n : MAX_MAPS; }

int mock_open_dirs(void)
{
	int n = 0;
	for (int i = 0; i < 64; i++) n += dirs[i] != NULL;
	return n;
}

int mock_has_mapping(const char *old)
{
	for (int i = 0; i < MAX_MAPS; i++)
		if (maps[i].used && strcmp(maps[i].old, old) == 0) return 1;
	return 0;
}

void mock_add_foreign_mapping(const char *old, const char *new_)
{
	for (int i = 0; i < MAX_MAPS; i++) {
		if (!maps[i].used) {
			maps[i].used = 1;
			snprintf(maps[i].old, PATH_LEN, "%s", old);
			snprintf(maps[i].new_, PATH_LEN, "%s", new_);
			return;
		}
	}
}

int mock_mapping_count(void)
{
	int n = 0;
	for (int i = 0; i < MAX_MAPS; i++) n += maps[i].used;
	return n;
}

/* lv2 accepts "//dev_hdd0/..." (Cobra itself maps "//dev_bdvd"). */
static void to_host(const char *lv2path, char *out)
{
	while (lv2path[0] == '/' && lv2path[1] == '/') lv2path++;
	snprintf(out, PATH_LEN, "%s%s", host_root, lv2path);
}

static int host_exists(const char *lv2path)
{
	char h[PATH_LEN];
	struct stat st;
	to_host(lv2path, h);
	return stat(h, &st) == 0;
}

static int matches(int i, const char *path)
{
	return maps[i].used && strncmp(path, maps[i].old, strlen(maps[i].old)) == 0;
}

/* Returns the path the kernel would really use for `path`. */
static void resolve(const char *path, char *out)
{
	int hit = -1;

	if (mock.kind == MOCK_HEN || mock.kind == MOCK_HEN_PARTIAL) {
		for (int i = 0; i < MAX_MAPS && hit < 0; i++)      /* oldest first */
			if (matches(i, path)) hit = i;
	} else {
		for (int i = MAX_MAPS - 1; i >= 0 && hit < 0; i--) /* highest slot */
			if (matches(i, path)) hit = i;
	}

	if (hit < 0) { snprintf(out, PATH_LEN, "%s", path); return; }

	snprintf(out, PATH_LEN, "%s%s", maps[hit].new_, path + strlen(maps[hit].old));

	int partial = mock.kind != MOCK_HEN;
	if (partial && maps[hit].new_[1] == '/' && !host_exists(out))
		snprintf(out, PATH_LEN, "%s", path);  /* fall back to original */
}

static int32_t lv2_err(void)
{
	switch (errno) {
	case ENOENT: return R3P_ENOENT;
	case EEXIST: return R3P_EEXIST;
	default:     return (int32_t)0x80010001;
	}
}

static int32_t do_map(const char *old, const char *new_)
{
	if (mock.kind == MOCK_STOCK) return R3P_ENOSYS;

	for (int i = 0; i < MAX_MAPS; i++) {
		if (maps[i].used && strcmp(maps[i].old, old) == 0) {
			if (new_ && *new_) snprintf(maps[i].new_, PATH_LEN, "%s", new_);
			else maps[i].used = 0;
			return 0;
		}
	}
	if (!new_ || !*new_) return 0;

	int limit = mock.table_full ? 0 : capacity;
	for (int i = 0; i < limit; i++) {      /* lowest free slot / list end */
		if (!maps[i].used) {
			if (strlen(old) >= PATH_LEN || strlen(new_) >= PATH_LEN) return EKRESOURCE;
			maps[i].used = 1;
			snprintf(maps[i].old, PATH_LEN, "%s", old);
			snprintf(maps[i].new_, PATH_LEN, "%s", new_);
			return 0;
		}
	}
	return EKRESOURCE;
}

static uint64_t do_sc8(uint64_t op, uint64_t a1)
{
	if (mock.kind == MOCK_STOCK || mock.sc8_disabled)
		return (uint64_t)(int64_t)R3P_ENOSYS;

	switch (op) {
	case R3P_OP_GET_VERSION:
		*(uint32_t *)(uintptr_t)a1 = 0x00090493;
		return 0;
	case R3P_OP_IS_HEN:
		if (mock.kind == MOCK_HEN || mock.kind == MOCK_HEN_PARTIAL) return 0x1337;
		return mock.lv1_peek_1337;          /* Cobra/Mamba: lv1 peek */
	case R3P_OP_HEN_REV:
		if (mock.kind == MOCK_HEN || mock.kind == MOCK_HEN_PARTIAL) return 0x0360;
		return 0x1122334455667788ULL;
	case R3P_OP_GET_MAMBA:
		if (mock.kind == MOCK_MAMBA) return 0x666;
		return 0x8899AABBCCDDEEFFULL;       /* Cobra/HEN: lv1 peek / junk */
	}
	return (uint64_t)(int64_t)R3P_ENOSYS;
}

uint64_t r3p_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3,
                     uint64_t a4, uint64_t a5, uint64_t a6)
{
	(void)a3; (void)a4; (void)a5; (void)a6;
	char real[PATH_LEN], host[PATH_LEN];
	const char *p = (const char *)(uintptr_t)a1;

	switch (num) {
	case R3P_SC_COBRA8:
		return do_sc8(a1, a2);

	case R3P_SC_MAP_PATH:
		return (uint64_t)(int64_t)do_map(p, (const char *)(uintptr_t)a2);

	case R3P_SC_FS_OPEN: {
		resolve(p, real); to_host(real, host);
		int fl = 0;
		if ((a2 & 3) == R3P_O_WRONLY) fl |= O_WRONLY;
		if (a2 & R3P_O_CREAT) fl |= O_CREAT;
		if (a2 & R3P_O_TRUNC) fl |= O_TRUNC;
		int fd = open(host, fl, 0666);
		if (fd < 0) return (uint64_t)(int64_t)lv2_err();
		*(int32_t *)(uintptr_t)a3 = fd;
		return 0;
	}
	case R3P_SC_FS_READ: {
		ssize_t n = read((int)a1, (void *)(uintptr_t)a2, (size_t)a3);
		if (n < 0) return (uint64_t)(int64_t)lv2_err();
		*(uint64_t *)(uintptr_t)a4 = (uint64_t)n;
		return 0;
	}
	case R3P_SC_FS_OPENDIR: {
		resolve(p, real); to_host(real, host);
		DIR *d = opendir(host);
		if (!d) return (uint64_t)(int64_t)lv2_err();
		for (int i = 0; i < 64; i++) {
			if (!dirs[i]) { dirs[i] = d; *(int32_t *)(uintptr_t)a2 = i; return 0; }
		}
		closedir(d);
		return (uint64_t)(int64_t)EKRESOURCE;
	}
	case R3P_SC_FS_READDIR: {
		r3p_dirent_t *e = (r3p_dirent_t *)(uintptr_t)a2;
		struct dirent *de = (a1 < 64 && dirs[a1]) ? readdir(dirs[a1]) : NULL;
		if (!de) { *(uint64_t *)(uintptr_t)a3 = 0; return 0; }
		memset(e, 0, sizeof(*e));
		snprintf(e->d_name, sizeof(e->d_name), "%s", de->d_name);
		e->d_namlen = (uint8_t)strlen(e->d_name);
		*(uint64_t *)(uintptr_t)a3 = sizeof(*e);
		return 0;
	}
	case R3P_SC_FS_CLOSEDIR:
		if (a1 < 64 && dirs[a1]) { closedir(dirs[a1]); dirs[a1] = NULL; }
		return 0;
	case R3P_SC_FS_STAT: {
		struct stat st;
		resolve(p, real); to_host(real, host);
		if (lstat(host, &st) != 0) return (uint64_t)(int64_t)lv2_err();
		uint32_t m = S_ISDIR(st.st_mode) ? R3P_S_IFDIR :
		             S_ISREG(st.st_mode) ? R3P_S_IFREG : 0120000;
		uint8_t *b = (uint8_t *)(uintptr_t)a2;
		memset(b, 0, R3P_STAT_BUF);
		b[0] = m >> 24; b[1] = m >> 16; b[2] = m >> 8; b[3] = m; /* big-endian */
		uint64_t sz = (uint64_t)st.st_size;   /* st_size, packed offset 36 */
		for (int i = 0; i < 8; i++) b[36 + i] = (uint8_t)(sz >> (56 - 8 * i));
		return 0;
	}
	case R3P_SC_FS_WRITE: {
		ssize_t n = write((int)a1, (const void *)(uintptr_t)a2, (size_t)a3);
		if (n < 0) return (uint64_t)(int64_t)lv2_err();
		*(uint64_t *)(uintptr_t)a4 = (uint64_t)n;
		return 0;
	}
	case R3P_SC_FS_CLOSE:
		close((int)a1);
		return 0;
	case R3P_SC_FS_MKDIR:
		resolve(p, real); to_host(real, host);
		return mkdir(host, (mode_t)a2) == 0 ? 0 : (uint64_t)(int64_t)lv2_err();
	case R3P_SC_FS_RMDIR:
		resolve(p, real); to_host(real, host);
		return rmdir(host) == 0 ? 0 : (uint64_t)(int64_t)lv2_err();
	case R3P_SC_FS_UNLINK:
		resolve(p, real); to_host(real, host);
		return unlink(host) == 0 ? 0 : (uint64_t)(int64_t)lv2_err();
	}
	return (uint64_t)(int64_t)R3P_ENOSYS;
}
