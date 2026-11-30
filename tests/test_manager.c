/* Host tests for src/manager.c against the mock lv2. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mock_lv2.h"
#include "sfo_build.h"
#include "../src/lv2_syscall.h"
#include "../src/manager.h"

static int failures;
static char root[512];
static r3p_mgr_t mgr;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; \
	printf("\n    FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); } } while (0)

static void sh(const char *fmt, const char *a, const char *b)
{
	char cmd[2048];
	snprintf(cmd, sizeof(cmd), fmt, a, b);
	if (system(cmd) != 0) { perror(cmd); exit(2); }
}

static void put(const char *lv2path, const char *content)
{
	char cmd[2048];
	snprintf(cmd, sizeof(cmd), "mkdir -p \"$(dirname '%s%s')\" && printf '%%s' '%s' > '%s%s'",
	         root, lv2path, content, root, lv2path);
	if (system(cmd) != 0) { perror("fixture"); exit(2); }
}

static void put_disc(const char *title_id, int extra_key)
{
	uint8_t sfo[1024];
	const char *keys[] = { "CATEGORY", "TITLE_ID", "VERSION" };
	const char *vals[] = { "DG", title_id, "01.00" };
	size_t n = sfo_build(sfo, sizeof(sfo), keys, vals, extra_key ? 3 : 2);
	char path[1024];
	snprintf(path, sizeof(path), "%s/dev_bdvd/PS3_GAME", root);
	sh("mkdir -p '%s'%s", path, "");
	strcat(path, "/PARAM.SFO");
	FILE *f = fopen(path, "wb");
	fwrite(sfo, 1, n, f);
	fclose(f);
}

static const char *rd(const char *lv2path)
{
	static char buf[64];
	int32_t fd;
	uint64_t n = 0;
	if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_OPEN, R3P_PTR(lv2path), R3P_O_RDONLY,
	                           R3P_PTR(&fd), 0, 0, 0)) != 0)
		return "<missing>";
	r3p_syscall(R3P_SC_FS_READ, (uint64_t)(uint32_t)fd, R3P_PTR(buf), sizeof(buf) - 1,
	            R3P_PTR(&n), 0, 0);
	r3p_syscall(R3P_SC_FS_CLOSE, (uint64_t)(uint32_t)fd, 0, 0, 0, 0, 0);
	buf[n] = 0;
	return buf;
}

#define READS(path, want) do { const char *_g = rd(path); \
	CHECK(strcmp(_g, want) == 0, "%s read \"%s\", want \"%s\"", path, _g, want); } while (0)

static void fixture(void)
{
	sh("rm -rf '%s' && mkdir -p '%s/dev_hdd0/tmp'", root, root);
	put("/dev_hdd0/rePatch/BLUS12345/data.bin", "MOD1");
	put("/dev_hdd0/rePatch/NPUB30000/x.bin",    "MOD2");
	put("/dev_hdd0/rePatch/BCUS98111/y.bin",    "MOD3");
	put("/dev_hdd0/rePatch/junk/z.bin",         "JUNK");
	sh("mkdir -p '%s/dev_hdd0/rePatch/BLES00001'%s", root, "");  /* empty */

	put("/dev_hdd0/game/BLUS12345/USRDIR/data.bin", "HDD1");
	put("/dev_hdd0/game/NPUB30000/USRDIR/x.bin",    "HDD2");
	put("/dev_bdvd/PS3_GAME/USRDIR/y.bin",          "DISC3");
	put("/dev_bdvd/PS3_GAME/USRDIR/data.bin",       "DISC1");
}

static void begin(const char *name, mock_kind_t kind, r3p_map_mode_t mode)
{
	printf("  %-40s", name);
	fixture();
	mock_reset(root, (mock_config_t){kind, 0, 0, 0});
	r3p_mgr_init(&mgr, mode, 0);
}

static void end(int before)
{
	r3p_mgr_clear_all(&mgr);
	CHECK(mock_mapping_count() == 0, "%d mapping(s) left after clear_all", mock_mapping_count());
	CHECK(mock_open_dirs() == 0, "%d dir handle(s) leaked", mock_open_dirs());
	printf(failures == before ? "ok\n" : "\n");
}

static void hdd_scan(mock_kind_t kind, r3p_map_mode_t mode, const char *name, int want_maps)
{
	int before = failures;
	begin(name, kind, mode);
	int n = r3p_mgr_scan_hdd(&mgr);
	CHECK(n == 3, "scan mapped %d titles, want 3 (empty and junk folders skipped)", n);
	CHECK(mock_mapping_count() == want_maps, "%d mappings, want %d", mock_mapping_count(), want_maps);
	READS("/dev_hdd0/game/BLUS12345/USRDIR/data.bin", "MOD1");
	READS("/dev_hdd0/game/NPUB30000/USRDIR/x.bin",    "MOD2");
	READS("/dev_bdvd/PS3_GAME/USRDIR/y.bin",          "DISC3"); /* disc not polled */

	/* Rescan picks up a new folder and does not duplicate the others. */
	put("/dev_hdd0/rePatch/NPEB00002/w.bin", "MOD4");
	n = r3p_mgr_scan_hdd(&mgr);
	CHECK(n == 4 && mock_mapping_count() == want_maps + 1, "rescan: %d titles, %d mappings",
	      n, mock_mapping_count());
	end(before);
}

int main(void)
{
	snprintf(root, sizeof(root), "%s/r3p_mgr_%d",
	         getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
	printf("title manager\n");

	hdd_scan(MOCK_COBRA, R3P_MAP_PARTIAL,  "HDD scan, Cobra partial", 3);
	hdd_scan(MOCK_HEN,   R3P_MAP_PER_FILE, "HDD scan, HEN per-file", 3);

	{	/* Disc insert, no change, swap, eject. */
		int before = failures;
		begin("disc insert / swap / eject", MOCK_COBRA, R3P_MAP_PARTIAL);

		CHECK(r3p_mgr_poll_disc(&mgr) == 0 && mgr.disc_id[0] == 0, "no disc reported a change");

		put_disc("BCUS98111", 0);
		CHECK(r3p_mgr_poll_disc(&mgr) == 1, "insert not seen");
		CHECK(strcmp(mgr.disc_id, "BCUS98111") == 0, "disc id \"%s\"", mgr.disc_id);
		READS("/dev_bdvd/PS3_GAME/USRDIR/y.bin", "MOD3");
		CHECK(r3p_mgr_poll_disc(&mgr) == 0, "unchanged disc reported a change");

		/* Different-size SFO: noticed on the next poll. */
		put_disc("BLUS12345", 1);
		CHECK(r3p_mgr_poll_disc(&mgr) == 1 && strcmp(mgr.disc_id, "BLUS12345") == 0,
		      "swap not seen (id \"%s\")", mgr.disc_id);
		READS("/dev_bdvd/PS3_GAME/USRDIR/y.bin",    "DISC3");
		READS("/dev_bdvd/PS3_GAME/USRDIR/data.bin", "MOD1");

		/* Same-size SFO (identical metadata): noticed by the periodic re-read. */
		put_disc("BCUS98111", 1);
		int seen = 0;
		for (int i = 0; i < R3P_DISC_REREAD && !seen; i++) seen = r3p_mgr_poll_disc(&mgr);
		CHECK(seen && strcmp(mgr.disc_id, "BCUS98111") == 0,
		      "same-size swap not seen within %d polls", R3P_DISC_REREAD);
		READS("/dev_bdvd/PS3_GAME/USRDIR/y.bin", "MOD3");

		sh("rm -rf '%s/dev_bdvd/PS3_GAME/PARAM.SFO'%s", root, "");
		CHECK(r3p_mgr_poll_disc(&mgr) == 1 && mgr.disc_id[0] == 0, "eject not seen");
		CHECK(mock_mapping_count() == 0, "%d mappings after eject", mock_mapping_count());
		READS("/dev_bdvd/PS3_GAME/USRDIR/y.bin", "DISC3");
		end(before);
	}

	{	/* Disc with no rePatch folder, and a disc with a corrupt SFO. */
		int before = failures;
		begin("disc without rePatch folder / bad SFO", MOCK_COBRA, R3P_MAP_PARTIAL);
		put_disc("BLES99999", 0);
		r3p_mgr_poll_disc(&mgr);
		CHECK(mock_mapping_count() == 0, "%d mappings", mock_mapping_count());
		sh("printf 'garbage' > '%s/dev_bdvd/PS3_GAME/PARAM.SFO'%s", root, "");
		r3p_mgr_poll_disc(&mgr);
		CHECK(mgr.disc_id[0] == 0 && mock_mapping_count() == 0, "bad SFO gave id \"%s\"",
		      mgr.disc_id);
		end(before);
	}

	{	/* More titles than Cobra's 32 table slots: map what fits, track it all. */
		int before = failures;
		begin("more titles than map slots", MOCK_COBRA, R3P_MAP_PARTIAL);
		for (int i = 0; i < 40; i++) {
			char p[128];
			snprintf(p, sizeof(p), "/dev_hdd0/rePatch/NPUB3%04d/f.bin", i);
			put(p, "M");
		}
		int n = r3p_mgr_scan_hdd(&mgr);
		CHECK(n == 32 && mock_mapping_count() == 32, "%d titles, %d mappings", n,
		      mock_mapping_count());
		end(before);
	}

	char cmd[600];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	(void)system(cmd);
	printf("%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
	return failures ? 1 : 0;
}
