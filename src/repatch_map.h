/*
 * r3patch - apply / remove the redirections for one title.
 *
 * Layout (mirrors the Vita plugin, where ux0:rePatch/<ID> mirrors app0:):
 *
 *   /dev_hdd0/rePatch/<TITLEID>/        == contents of the game's USRDIR
 *
 * A file placed there replaces the file at the same relative path in:
 *   R3P_SRC_HDD   /dev_hdd0/game/<TITLEID>/USRDIR   (HDD games and updates)
 *   R3P_SRC_DISC  /dev_bdvd/PS3_GAME/USRDIR         (disc, ISO, JB folder)
 * Every file not present in the rePatch folder keeps loading from the game.
 *
 * How it is done depends on r3p_map_mode_t (see payload_detect.h):
 *   R3P_MAP_PARTIAL   one mapping per source:  "<src>/" -> "//<rePatch>/"
 *   R3P_MAP_PER_FILE  one mapping per file per source
 *
 * Every mapping this module adds is recorded in a caller-supplied buffer, so
 * r3p_title_remove() takes away exactly what was added, even if the rePatch
 * folder changed in between. A file whose path cannot be recorded is not
 * mapped.
 *
 * The module uses no libc, so it builds with either PS3 SDK.
 */
#ifndef R3P_REPATCH_MAP_H
#define R3P_REPATCH_MAP_H

#include <stddef.h>
#include <stdint.h>

#include "payload_detect.h"

#define R3P_ROOT        "/dev_hdd0/rePatch"
#define R3P_PATH_MAX    1024  /* below HEN/Cobra MAX_PATH (0x420)         */
#define R3P_MAX_DEPTH   16

/* Sources (bitmask). Pass R3P_SRC_DISC only when the disc in /dev_bdvd
 * belongs to this title. */
#define R3P_SRC_HDD     (1u << 0)
#define R3P_SRC_DISC    (1u << 1)

typedef struct {
	char           title_id[10];
	r3p_map_mode_t mode;
	uint32_t       count;      /* mappings currently applied              */
	uint32_t       skipped;    /* files left unmapped (limits, errors)    */
	int32_t        last_err;   /* last lv2 error from map_path, or 0      */

	/* Recorded oldpaths, each NUL-terminated, back to back. */
	char          *rec;
	size_t         rec_cap;
	size_t         rec_used;
} r3p_title_t;

/* Bind a tracking buffer to t. 16 KB is roughly 150-200 per-file mappings. */
void r3p_title_init(r3p_title_t *t, char *rec_buf, size_t rec_cap);

/* Valid PS3 title IDs are 9 characters, A-Z and 0-9 (e.g. BLUS12345). */
int r3p_title_id_valid(const char *title_id);

/*
 * Map /dev_hdd0/rePatch/<title_id> over the selected sources.
 * Removes anything t had applied before. map_flags are passed to syscall 35
 * (honoured by HEN only, e.g. R3P_MAPF_HEN_MAX_PRIORITY).
 *
 * Returns the number of mappings applied (0 if there is no rePatch folder),
 * or -1 for a bad argument. Partial failures are reported in t->skipped and
 * t->last_err; what did get mapped stays mapped and is recorded.
 */
int r3p_title_apply(r3p_title_t *t, const char *title_id, r3p_map_mode_t mode,
                    uint32_t map_flags, uint32_t sources);

/* Remove every mapping recorded in t. Safe to call when nothing is applied. */
void r3p_title_remove(r3p_title_t *t);

/* 1 = directory, 0 = regular file, -1 = missing or other. */
int r3p_fs_is_dir(const char *path);

#endif /* R3P_REPATCH_MAP_H */
