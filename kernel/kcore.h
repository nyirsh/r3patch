/*
 * r3patch kernel plugin - the logic, with no lv2 calls (host-tested in
 * tests/test_kcore.c).
 *
 * The kernel plugin hooks two lv2 functions:
 *   load_process  sees every process that starts; a game's EBOOT path tells
 *                 us which title is running (rk_classify_launch).
 *   open_path     sees every path lv2 resolves; while a game with a rePatch
 *                 folder runs, a path inside its USRDIR becomes a candidate
 *                 in /dev_hdd0/rePatch/<ID>/ (rk_candidate). The glue in
 *                 main.c uses it only if that file exists.
 */
#ifndef R3P_KCORE_H
#define R3P_KCORE_H

#include <stddef.h>
#include <stdint.h>

#define RK_ROOT       "/dev_hdd0/rePatch/"
#define RK_HDD_GAME   "/dev_hdd0/game/"
#define RK_DISC_USR   "/dev_bdvd/PS3_GAME/USRDIR/"
#define RK_DISC_GAME  "/dev_bdvd/PS3_GAME/"
#define RK_DISC_SFO   "/dev_bdvd/PS3_GAME/PARAM.SFO"
#define RK_VSH_SELF   "/dev_flash/vsh/module/vsh.self"
#define RK_PATH_MAX   1024   /* lv2 MAX_PATH is 0x420 */

typedef enum {
	RK_LAUNCH_OTHER = 0, /* not a game, not VSH: state unchanged           */
	RK_LAUNCH_HDD,       /* /dev_hdd0/game/<ID>/...: id filled             */
	RK_LAUNCH_DISC,      /* /dev_bdvd/PS3_GAME/...: id from PARAM.SFO      */
	RK_LAUNCH_VSH        /* VSH again: the game has exited                 */
} rk_launch_t;

/* What is running. Filled by the glue on each launch. */
typedef struct {
	int  active;            /* a game with a rePatch folder is running     */
	int  disc;              /* the disc in /dev_bdvd belongs to that game  */
	char id[10];            /* its TITLE_ID                                */
	char hdd_usr[48];       /* "/dev_hdd0/game/<ID>/USRDIR/"               */
	size_t hdd_usr_len;
} rk_state_t;

int rk_title_id_valid(const char *id);

/* Classify a load_process path. For RK_LAUNCH_HDD, id gets the title ID. */
rk_launch_t rk_classify_launch(const char *path, char id[10]);

/* Set s for title id (valid ID), with or without the disc. active is left
 * to the caller (it depends on the rePatch folder existing). */
void rk_state_set(rk_state_t *s, const char *id, int disc);

/* "/dev_hdd0/rePatch/<ID>" (no trailing slash) into out. -1 if it does not
 * fit. */
int rk_title_dir(const char *id, char *out, size_t cap);

/*
 * If path is inside the running game's USRDIR (HDD or disc), write
 * "/dev_hdd0/rePatch/<ID>/<rest>" to out and return 1. Otherwise (or if it
 * would not fit, or rest is empty) return 0. A doubled leading '/' is
 * accepted, as lv2 does.
 */
int rk_candidate(const rk_state_t *s, const char *path, char *out, size_t cap);

/* The part of path after the running title's USRDIR/ (HDD, or the disc's when
 * s->disc is set), or NULL if path isn't inside it or names USRDIR itself:
 * whether rk_candidate would have something to build, without building it. */
const char *rk_rest(const rk_state_t *s, const char *path);

/* --- hook instructions ---------------------------------------------------- */

/* "b to" (lk=1: "bl to") placed at address from, into *out. 0 if the
 * distance is outside the 26-bit branch range (+-32 MB) or unaligned. */
int rk_make_b(uint64_t from, uint64_t to, uint32_t lk, uint32_t *out);

/* stdu r1,-x(r1) or mflr r0: a function's usual first instruction. */
int rk_is_prologue(uint32_t insn);

/* A function's first instruction, found at `from`, moved to `to`. A relative
 * branch (another payload's hook) is retargeted; a prologue instruction is
 * copied; anything else is refused (0). */
int rk_relocate_first(uint32_t insn, uint64_t from, uint64_t to, uint32_t *out);

/* freestanding string helpers, shared with main.c */
size_t rk_strlen(const char *s);
int    rk_starts(const char *s, const char *prefix);
int    rk_streq(const char *a, const char *b);

#endif
