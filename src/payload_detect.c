/*
 * r3patch - kernel payload and map_path capability detection.
 * See payload_detect.h for the overall approach.
 *
 * Source references (read Nov 2026):
 *   Cobra 8.5  xXEvilnatXx/Cobra-PS3   8.5/4.93/CEX/SRC/stage2/{main,mappath}.c
 *   Mamba      aldostools/Mamba        stage2/{main,mappath}.c
 *   HEN        PS3Xploit/PS3HEN        payload/{main,mappath}.c
 *   webMAN MOD aldostools/webMAN-MOD   include/init/firmware.h, include/cpursx.h
 */
#include "payload_detect.h"
#include "lv2_syscall.h"

static int64_t sc8(uint64_t op, uint64_t a1)
{
	return (int64_t)r3p_syscall(R3P_SC_COBRA8, op, a1, 0, 0, 0, 0);
}

/* --- payload identification ---------------------------------------------- */

r3p_payload_t r3p_detect_payload(uint32_t *version, uint32_t *hen_rev)
{
	uint32_t ver = 0;
	if (version) *version = 0;
	if (hen_rev) *hen_rev = 0;

	/* All three payloads implement GET_VERSION and return 0. Stock firmware,
	 * or a payload with syscalls disabled, returns an error instead. */
	if (R3P_SC_RET(sc8(R3P_OP_GET_VERSION, R3P_PTR(&ver))) != 0)
		return R3P_PAYLOAD_NONE;
	if (version) *version = ver;

	/* HEN answers 0x1337 with 0x1337. Cobra and Mamba have no handler and
	 * fall through to an lv1 peek of address 0x1337, which is what webMAN
	 * relies on too. A peek coincidentally returning 0x1337 is not a risk
	 * for mapping, because the mode comes from the probe, not from this. */
	if ((uint64_t)sc8(R3P_OP_IS_HEN, 0) == R3P_IS_HEN_MAGIC) {
		if (hen_rev) *hen_rev = (uint32_t)sc8(R3P_OP_HEN_REV, 0);
		return R3P_PAYLOAD_HEN;
	}

	if ((uint64_t)sc8(R3P_OP_GET_MAMBA, 0) == R3P_MAMBA_MAGIC)
		return R3P_PAYLOAD_MAMBA;

	return R3P_PAYLOAD_COBRA;
}

/* --- syscall 35 wrappers -------------------------------------------------- */

int32_t r3p_map_path(const char *oldpath, const char *newpath, uint32_t flags)
{
	/* Cobra/Mamba read 2 args; HEN reads a 3rd (flags). An extra register
	 * is harmless on the 2-arg versions. Entries added through syscall 35
	 * are not tagged FLAG_TABLE, so webMAN's unmap-all does not remove them. */
	return R3P_SC_RET(r3p_syscall(R3P_SC_MAP_PATH, R3P_PTR(oldpath),
	                              R3P_PTR(newpath), flags, 0, 0, 0));
}

int32_t r3p_unmap_path(const char *oldpath)
{
	return R3P_SC_RET(r3p_syscall(R3P_SC_MAP_PATH, R3P_PTR(oldpath), 0, 0,
	                              0, 0, 0));
}

/* --- minimal fs helpers --------------------------------------------------- */

static int32_t fs_open(const char *path, int flags, int32_t *fd)
{
	return R3P_SC_RET(r3p_syscall(R3P_SC_FS_OPEN, R3P_PTR(path), flags,
	                              R3P_PTR(fd), 0666, 0, 0));
}

static void fs_close(int32_t fd)
{
	r3p_syscall(R3P_SC_FS_CLOSE, (uint64_t)(uint32_t)fd, 0, 0, 0, 0, 0);
}

static int32_t fs_write(int32_t fd, const void *buf, uint64_t len)
{
	uint64_t written = 0;
	int32_t ret = R3P_SC_RET(r3p_syscall(R3P_SC_FS_WRITE, (uint64_t)(uint32_t)fd,
	                                     R3P_PTR(buf), len, R3P_PTR(&written),
	                                     0, 0));
	return (ret == 0 && written != len) ? -1 : ret;
}

static int32_t fs_simple(uint64_t num, const char *path, uint64_t mode)
{
	return R3P_SC_RET(r3p_syscall(num, R3P_PTR(path), mode, 0, 0, 0, 0));
}

/* --- partial-mapping probe ------------------------------------------------ */

/*
 * 1. Create R3P_PROBE_FILE (a real file).
 * 2. Map R3P_PROBE_DIR -> "//" + R3P_PROBE_MISSING (a directory that does
 *    not exist).
 * 3. Open R3P_PROBE_FILE.
 *      - Partial mapping (Cobra 8.5, Mamba): the redirected file is missing,
 *        so the payload falls back to the original path and the open works.
 *      - No partial mapping (HEN today): the open is redirected to the
 *        missing path and fails.
 * 4. Unmap first, then delete the probe file and directory, so the deletes
 *    themselves are never redirected.
 *
 * Opens are used, not stat: open_path_hook is only confirmed for opens.
 */
r3p_map_mode_t r3p_probe_map_mode(int32_t *err)
{
	static const char byte = 'R';
	int32_t fd = -1, ret;
	r3p_map_mode_t mode = R3P_MAP_NONE;

	if (err) *err = 0;

	/* If the "missing" path really exists, the probe would wrongly report
	 * PARTIAL. Remove a stale file left there by an earlier crash. */
	fs_simple(R3P_SC_FS_UNLINK, R3P_PROBE_MISSING "/probe.bin", 0);
	if (fs_open(R3P_PROBE_MISSING "/probe.bin", R3P_O_RDONLY, &fd) == 0) {
		fs_close(fd);
		if (err) *err = R3P_EEXIST;
		return R3P_MAP_NONE;
	}

	ret = fs_simple(R3P_SC_FS_MKDIR, R3P_PROBE_DIR, 0777);
	if (ret != 0 && ret != R3P_EEXIST) {
		if (err) *err = ret;
		return R3P_MAP_NONE;
	}

	ret = fs_open(R3P_PROBE_FILE, R3P_O_WRONLY | R3P_O_CREAT | R3P_O_TRUNC, &fd);
	if (ret == 0) {
		ret = fs_write(fd, &byte, 1);
		fs_close(fd);
	}
	if (ret != 0) {
		if (err) *err = ret;
		goto cleanup_files;
	}

	ret = r3p_map_path(R3P_PROBE_DIR, R3P_PROBE_TARGET, 0);
	if (ret != 0) {
		/* Table full (Cobra/Mamba EKRESOURCE; HEN collapses errors to -1)
		 * or syscall 35 absent (ENOSYS). */
		if (err) *err = ret;
		goto cleanup_files;
	}

	if (fs_open(R3P_PROBE_FILE, R3P_O_RDONLY, &fd) == 0) {
		fs_close(fd);
		mode = R3P_MAP_PARTIAL;
	} else {
		mode = R3P_MAP_PER_FILE;
	}

	r3p_unmap_path(R3P_PROBE_DIR);

cleanup_files:
	fs_simple(R3P_SC_FS_UNLINK, R3P_PROBE_FILE, 0);
	fs_simple(R3P_SC_FS_RMDIR, R3P_PROBE_DIR, 0);
	return mode;
}

/* --- combined ------------------------------------------------------------- */

int r3p_detect(r3p_env_t *env)
{
	env->payload = r3p_detect_payload(&env->version, &env->hen_rev);

	/* Probe even when syscall 8 looks absent: PS3MAPI can partially disable
	 * syscall 8 (Cobra returns ENOSYS for GET_VERSION at level >= 2) while
	 * syscall 35 keeps working. On stock firmware syscall 35 returns ENOSYS
	 * and the probe stops before mapping anything. */
	env->mode = r3p_probe_map_mode(&env->probe_err);
	return env->mode == R3P_MAP_NONE ? -1 : 0;
}

const char *r3p_payload_name(r3p_payload_t p)
{
	switch (p) {
	case R3P_PAYLOAD_COBRA: return "Cobra";
	case R3P_PAYLOAD_MAMBA: return "Mamba";
	case R3P_PAYLOAD_HEN:   return "HEN";
	default:                return "none";
	}
}

const char *r3p_map_mode_name(r3p_map_mode_t m)
{
	switch (m) {
	case R3P_MAP_PARTIAL:  return "partial";
	case R3P_MAP_PER_FILE: return "per-file";
	default:               return "none";
	}
}
