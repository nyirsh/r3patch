/*
 * Host tests for the kernel plugin's logic (kernel/kcore.c): which launches
 * count as a game, and which opened paths get a rePatch candidate.
 */
#include <stdio.h>
#include <string.h>

#include "../kernel/kcore.h"

static int fails;

#define CHECK(cond) do { if (!(cond)) { \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); fails++; } } while (0)

static void test_classify(void)
{
	char id[10];

	CHECK(rk_classify_launch("/dev_hdd0/game/NPUA80543/USRDIR/EBOOT.BIN", id) == RK_LAUNCH_HDD);
	CHECK(strcmp(id, "NPUA80543") == 0);
	CHECK(rk_classify_launch("//dev_hdd0/game/BLUS30443/USRDIR/EBOOT.BIN", id) == RK_LAUNCH_HDD);
	CHECK(strcmp(id, "BLUS30443") == 0);

	CHECK(rk_classify_launch("/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN", id) == RK_LAUNCH_DISC);
	CHECK(rk_classify_launch("/dev_flash/vsh/module/vsh.self", id) == RK_LAUNCH_VSH);

	/* not games */
	CHECK(rk_classify_launch("/dev_flash/sys/external/libsysutil.sprx", id) == RK_LAUNCH_OTHER);
	CHECK(rk_classify_launch("emer_init.self", id) == RK_LAUNCH_OTHER);
	CHECK(rk_classify_launch(NULL, id) == RK_LAUNCH_OTHER);
	/* malformed IDs */
	CHECK(rk_classify_launch("/dev_hdd0/game/npua80543/USRDIR/EBOOT.BIN", id) == RK_LAUNCH_OTHER);
	CHECK(rk_classify_launch("/dev_hdd0/game/NPUA8054/USRDIR/EBOOT.BIN", id) == RK_LAUNCH_OTHER);
	CHECK(rk_classify_launch("/dev_hdd0/game/NPUA805430/USRDIR/EBOOT.BIN", id) == RK_LAUNCH_OTHER);
	CHECK(rk_classify_launch("/dev_hdd0/game/NPUA", id) == RK_LAUNCH_OTHER);
	CHECK(id[0] == 0);
}

static void test_candidate(void)
{
	rk_state_t s;
	char out[RK_PATH_MAX];

	memset(&s, 0, sizeof(s));
	rk_state_set(&s, "NPUA80543", 0);
	CHECK(strcmp(s.hdd_usr, "/dev_hdd0/game/NPUA80543/USRDIR/") == 0);

	/* inactive: nothing */
	CHECK(!rk_candidate(&s, "/dev_hdd0/game/NPUA80543/USRDIR/a.psarc", out, sizeof(out)));

	s.active = 1;
	CHECK(rk_candidate(&s, "/dev_hdd0/game/NPUA80543/USRDIR/patch_data002.psarc", out, sizeof(out)));
	CHECK(strcmp(out, "/dev_hdd0/rePatch/NPUA80543/patch_data002.psarc") == 0);
	CHECK(rk_candidate(&s, "//dev_hdd0/game/NPUA80543/USRDIR/sub/dir/f.txt", out, sizeof(out)));
	CHECK(strcmp(out, "/dev_hdd0/rePatch/NPUA80543/sub/dir/f.txt") == 0);

	/* the USRDIR itself, other titles, outside USRDIR, relative */
	CHECK(!rk_candidate(&s, "/dev_hdd0/game/NPUA80543/USRDIR/", out, sizeof(out)));
	CHECK(!rk_candidate(&s, "/dev_hdd0/game/NPUA80543/USRDIR", out, sizeof(out)));
	CHECK(!rk_rest(&s, "/dev_hdd0/game/NPUA80543/USRDIR/"));
	CHECK(!rk_rest(&s, "/dev_hdd0/game/OTHER0000/USRDIR/a"));
	CHECK(rk_rest(&s, "/dev_hdd0/game/NPUA80543/USRDIR/sub/f") &&
	      rk_streq(rk_rest(&s, "/dev_hdd0/game/NPUA80543/USRDIR/sub/f"), "sub/f"));
	{
		char small[40];
		CHECK(rk_rest(&s, "/dev_hdd0/game/NPUA80543/USRDIR/a_rather_long_name.psarc"));
		CHECK(!rk_candidate(&s, "/dev_hdd0/game/NPUA80543/USRDIR/a_rather_long_name.psarc",
		                    small, sizeof(small)));
	}
	CHECK(!rk_candidate(&s, "/dev_hdd0/game/BLUS30443/USRDIR/x", out, sizeof(out)));
	CHECK(!rk_candidate(&s, "/dev_hdd0/game/NPUA80543/PARAM.SFO", out, sizeof(out)));
	CHECK(!rk_candidate(&s, "/dev_hdd0/rePatch/NPUA80543/x", out, sizeof(out)));
	CHECK(!rk_candidate(&s, "dev_hdd0/game/NPUA80543/USRDIR/x", out, sizeof(out)));

	/* disc only when it is this game's disc */
	CHECK(!rk_candidate(&s, "/dev_bdvd/PS3_GAME/USRDIR/data.bin", out, sizeof(out)));
	s.disc = 1;
	CHECK(rk_candidate(&s, "/dev_bdvd/PS3_GAME/USRDIR/data.bin", out, sizeof(out)));
	CHECK(strcmp(out, "/dev_hdd0/rePatch/NPUA80543/data.bin") == 0);
	CHECK(!rk_candidate(&s, "/dev_bdvd/PS3_GAME/PARAM.SFO", out, sizeof(out)));

	/* does not fit */
	CHECK(!rk_candidate(&s, "/dev_hdd0/game/NPUA80543/USRDIR/abcdefgh", out, 30));
}

static void test_title_dir(void)
{
	char out[64];
	CHECK(rk_title_dir("BLES01234", out, sizeof(out)) == 0);
	CHECK(strcmp(out, "/dev_hdd0/rePatch/BLES01234") == 0);
	CHECK(rk_title_dir("BLES01234", out, 10) == -1);
}

static void test_branches(void)
{
	const uint64_t F = 0x8000000000297638ULL;  /* open_path on 4.93 */
	uint32_t ins;

	/* forward, backward, link bit */
	CHECK(rk_make_b(F, F + 0x100, 0, &ins) && ins == 0x48000100u);
	CHECK(rk_make_b(F, F - 0x100, 0, &ins) && ins == 0x4BFFFF00u);
	CHECK(rk_make_b(F, F + 8, 1, &ins) && ins == 0x48000009u);
	/* range: +-32 MB, aligned */
	CHECK(rk_make_b(F, F + 0x1FFFFFC, 0, &ins));
	CHECK(!rk_make_b(F, F + 0x2000000, 0, &ins));
	CHECK(rk_make_b(F, F - 0x2000000, 0, &ins) && ins == 0x4A000000u);
	CHECK(!rk_make_b(F, F - 0x2000004, 0, &ins));
	CHECK(!rk_make_b(F, F + 2, 0, &ins));

	/* Cobra's hook at F: "b F+0x10000" moved to a stub 0x200000 below F
	 * must still reach F+0x10000. */
	uint32_t cobra;
	CHECK(rk_make_b(F, F + 0x10000, 0, &cobra));
	uint64_t to = F - 0x200000;
	CHECK(rk_relocate_first(cobra, F, to, &ins));
	CHECK((ins >> 26) == 18 && (ins & 3) == 0);
	int64_t off = (int64_t)((int32_t)((ins & 0x03FFFFFCu) << 6) >> 6);
	CHECK(to + (uint64_t)off == F + 0x10000);
	/* backward branch moved forward */
	CHECK(rk_make_b(F, F - 0x40000, 0, &cobra));
	CHECK(rk_relocate_first(cobra, F, F + 0x100000, &ins));
	off = (int64_t)((int32_t)((ins & 0x03FFFFFCu) << 6) >> 6);
	CHECK(F + 0x100000 + (uint64_t)off == F - 0x40000);
	/* out of range after the move */
	CHECK(!rk_relocate_first(cobra, F, F + 0x2000000, &ins));

	/* prologues are copied, other instructions refused */
	CHECK(rk_relocate_first(0xF821FF61u, F, 0, &ins) && ins == 0xF821FF61u); /* stdu r1,-0xa0(r1) */
	CHECK(rk_relocate_first(0x7C0802A6u, F, 0, &ins) && ins == 0x7C0802A6u); /* mflr r0 */
	CHECK(!rk_relocate_first(0x4182000Cu, F, 0, &ins));                      /* beq (relative) */
	CHECK(!rk_relocate_first(0x60000000u, F, 0, &ins));                      /* nop */
	CHECK(!rk_relocate_first(0xF8210001u | (2u << 16) , F, 0, &ins));       /* stdu r1,x(r2) */
}

int main(void)
{
	test_branches();
	test_classify();
	test_candidate();
	test_title_dir();
	printf("test_kcore: %s\n", fails ? "FAILED" : "ok");
	return fails != 0;
}
