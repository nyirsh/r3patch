/*
 * r3patch - kernel payload and map_path capability detection.
 *
 * Two independent answers:
 *   1. Which payload is running (Cobra / Mamba / HEN), from syscall 8 opcodes.
 *      Used only to pick extras such as HEN's FLAG_MAX_PRIORITY.
 *   2. Whether "partial" mapping works (a target starting with "//" falls back
 *      to the original file when the redirected one is missing). This is
 *      tested directly on the console, not inferred from the payload type.
 */
#ifndef R3P_PAYLOAD_DETECT_H
#define R3P_PAYLOAD_DETECT_H

#include <stdint.h>

typedef enum {
	R3P_PAYLOAD_NONE = 0, /* no payload, or syscall 8 (partly) disabled;
	                         mode may still be usable if syscall 35 works */
	R3P_PAYLOAD_COBRA,
	R3P_PAYLOAD_MAMBA,
	R3P_PAYLOAD_HEN,
} r3p_payload_t;

typedef enum {
	R3P_MAP_NONE = 0,  /* sys_map_path unusable: do nothing               */
	R3P_MAP_PARTIAL,   /* one "//target" mapping per directory            */
	R3P_MAP_PER_FILE,  /* one mapping per replaced file                   */
} r3p_map_mode_t;

typedef struct {
	r3p_payload_t  payload;
	uint32_t       version;   /* raw SYSCALL8 GET_VERSION value            */
	uint32_t       hen_rev;   /* HEN only, e.g. 0x0360                     */
	r3p_map_mode_t mode;
	int32_t        probe_err; /* 0, or the lv2 error that stopped the probe */
} r3p_env_t;

/* Probe locations. The missing target must not share a prefix with the probe
 * directory, because map_path matches oldpath as a plain string prefix. */
#define R3P_PROBE_DIR     "/dev_hdd0/tmp/r3patch_probe"
#define R3P_PROBE_FILE    R3P_PROBE_DIR "/probe.bin"
#define R3P_PROBE_MISSING "/dev_hdd0/tmp/.r3p_missing"
#define R3P_PROBE_TARGET  "/" R3P_PROBE_MISSING   /* "//dev_hdd0/..." */

/* Identify the payload only (cheap, no filesystem access). */
r3p_payload_t r3p_detect_payload(uint32_t *version, uint32_t *hen_rev);

/* Run the partial-mapping probe. Leaves no files or mappings behind.
 * Returns R3P_MAP_NONE and sets *err if the probe could not run. */
r3p_map_mode_t r3p_probe_map_mode(int32_t *err);

/* Both of the above. Returns 0 if a usable mapping mode was found. */
int r3p_detect(r3p_env_t *env);

/* Thin wrappers over syscall 35. flags are honoured by HEN only. */
int32_t r3p_map_path(const char *oldpath, const char *newpath, uint32_t flags);
int32_t r3p_unmap_path(const char *oldpath);

const char *r3p_payload_name(r3p_payload_t p);
const char *r3p_map_mode_name(r3p_map_mode_t m);

#endif /* R3P_PAYLOAD_DETECT_H */
