/*
 * r3patch - which titles are mapped, and when.
 *
 * HDD titles: every folder /dev_hdd0/rePatch/<TITLEID> is mapped over
 *   /dev_hdd0/game/<TITLEID>/USRDIR at scan time (boot, or on request), so
 *   the mapping is already in place when the game starts.
 * Disc title: /dev_bdvd/PS3_GAME/PARAM.SFO is polled (stat only, plus an
 *   occasional re-read); when the disc's TITLE_ID changes, its rePatch
 *   folder is mapped over /dev_bdvd/PS3_GAME/USRDIR.
 *
 * All tracking memory is inside r3p_mgr_t (no malloc).
 */
#ifndef R3P_MANAGER_H
#define R3P_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "lv2_syscall.h"
#include "payload_detect.h"
#include "repatch_map.h"

#define R3P_MAX_TITLES     64
#define R3P_HDD_ARENA      (48 * 1024)  /* recorded oldpaths, all HDD titles */
#define R3P_DISC_REC       (16 * 1024)
#define R3P_SFO_MAX        4096
#define R3P_DISC_SFO       "/dev_bdvd/PS3_GAME/PARAM.SFO"
#define R3P_DISC_REREAD    20  /* re-read the SFO every N polls regardless */

typedef struct {
	r3p_map_mode_t mode;
	uint32_t       map_flags;

	r3p_title_t    hdd[R3P_MAX_TITLES];
	uint32_t       n_hdd;
	uint32_t       hdd_dropped;  /* titles not mapped: slots or arena full */
	char           arena[R3P_HDD_ARENA];
	size_t         arena_used;

	r3p_title_t    disc;
	char           disc_rec[R3P_DISC_REC];
	char           disc_id[10];   /* "" when no disc / no valid ID        */
	uint8_t        disc_stat[R3P_STAT_BUF];
	int            disc_present;
	uint32_t       polls;
	uint8_t        sfo[R3P_SFO_MAX];
} r3p_mgr_t;

void r3p_mgr_init(r3p_mgr_t *m, r3p_map_mode_t mode, uint32_t map_flags);

/* Remove all HDD mappings, then map every folder in /dev_hdd0/rePatch.
 * Returns the number of titles mapped. */
int r3p_mgr_scan_hdd(r3p_mgr_t *m);
void r3p_mgr_clear_hdd(r3p_mgr_t *m);

/* Check the disc; remap if it changed. Returns 1 if the disc changed. */
int r3p_mgr_poll_disc(r3p_mgr_t *m);

/* Remove every mapping r3patch added. */
void r3p_mgr_clear_all(r3p_mgr_t *m);

#endif
