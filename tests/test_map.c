/*
 * Host tests for src/repatch_map.c against the mock lv2 in mock_lv2.c.
 * Reads go through the mock's open path, so they see the same redirections
 * a game would.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mock_lv2.h"
#include "../src/lv2_syscall.h"
#include "../src/repatch_map.h"

static int failures;
static char root[512];

#define CHECK(cond, ...) do { if (!(cond)) { failures++; \
	printf("\n    FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); } } while (0)

#define ID   "BLUS12345"
#define HDD  "/dev_hdd0/game/" ID "/USRDIR"
#define DISC "/dev_bdvd/PS3_GAME/USRDIR"
#define MOD  R3P_ROOT "/" ID

static void put(const char *lv2path, const char *content)
{
	char cmd[2048];
	snprintf(cmd, sizeof(cmd), "mkdir -p \"$(dirname '%s%s')\" && printf '%%s' '%s' > '%s%s'",
	         root, lv2path, content, root, lv2path);
	if (system(cmd) != 0) { perror("fixture"); exit(2); }
}

static void fixture(void)
{
	char cmd[1100];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s' && mkdir -p '%s'", root, root);
	if (system(cmd) != 0) { perror("setup"); exit(2); }

	put(MOD "/data.bin",       "MOD");
	put(MOD "/sub/b.bin",      "MODB");

	put(HDD "/data.bin",       "HDD");
	put(HDD "/other.bin",      "HDDO");
	put(HDD "/sub/b.bin",      "HDDB");
	put(HDD "/sub/c.bin",      "HDDC");
	put("/dev_hdd0/game/" ID "/USRDIR2/data.bin", "SIB");

	put(DISC "/data.bin",      "DISC");
	put(DISC "/other.bin",     "DISCO");
	put(DISC "/sub/b.bin",     "DISCB");
	put(DISC "/sub/c.bin",     "DISCC");
}

/* Read a file the way a game would: through lv2 open/read. */
static const char *rd(const char *lv2path)
{
	static char buf[64];
	int32_t fd;
	uint64_t n = 0;
	if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_OPEN, R3P_PTR(lv2path), R3P_O_RDONLY,
	                           R3P_PTR(&fd), 0, 0, 0)) != 0)
		return "<missing>";
	r3p_syscall(R3P_SC_FS_READ, (uint64_t)(uint32_t)fd, R3P_PTR(buf),
	            sizeof(buf) - 1, R3P_PTR(&n), 0, 0);
	r3p_syscall(R3P_SC_FS_CLOSE, (uint64_t)(uint32_t)fd, 0, 0, 0, 0, 0);
	buf[n] = 0;
	return buf;
}

#define READS(path, want) do { const char *_g = rd(path); \
	CHECK(strcmp(_g, want) == 0, "%s read \"%s\", want \"%s\"", path, _g, want); } while (0)

static void check_redirected(int disc_too)
{
	READS(HDD "/data.bin",   "MOD");
	READS(HDD "/other.bin",  "HDDO");
	READS(HDD "/sub/b.bin",  "MODB");
	READS(HDD "/sub/c.bin",  "HDDC");
	READS("/dev_hdd0/game/" ID "/USRDIR2/data.bin", "SIB");
	READS(DISC "/data.bin",  disc_too ? "MOD" : "DISC");
	READS(DISC "/other.bin", "DISCO");
	READS(DISC "/sub/b.bin", disc_too ? "MODB" : "DISCB");
	READS(DISC "/sub/c.bin", "DISCC");
}

static void check_original(void)
{
	READS(HDD "/data.bin",  "HDD");
	READS(HDD "/sub/b.bin", "HDDB");
	READS(DISC "/data.bin", "DISC");
}

static void begin(const char *name, mock_kind_t kind)
{
	printf("  %-44s", name);
	fixture();
	mock_reset(root, (mock_config_t){kind, 0, 0, 0});
}

static void end(int before)
{
	CHECK(mock_open_dirs() == 0, "%d directory handle(s) leaked", mock_open_dirs());
	printf(failures == before ? "ok\n" : "\n");
}

static char recbuf[16384];

static void mode_case(const char *name, mock_kind_t kind, r3p_map_mode_t mode,
                      uint32_t sources, int want_count, int disc_too)
{
	int before = failures;
	r3p_title_t t;
	begin(name, kind);
	r3p_title_init(&t, recbuf, sizeof(recbuf));

	int n = r3p_title_apply(&t, ID, mode, 0, sources);
	CHECK(n == want_count, "apply returned %d, want %d", n, want_count);
	CHECK(mock_mapping_count() == want_count, "%d mappings, want %d",
	      mock_mapping_count(), want_count);
	CHECK(t.skipped == 0, "skipped %u", t.skipped);
	check_redirected(disc_too);

	/* Applying again must replace, not duplicate. */
	n = r3p_title_apply(&t, ID, mode, 0, sources);
	CHECK(n == want_count && mock_mapping_count() == want_count,
	      "re-apply: %d / %d mappings", n, mock_mapping_count());

	r3p_title_remove(&t);
	CHECK(mock_mapping_count() == 0, "%d mappings left after remove", mock_mapping_count());
	check_original();
	end(before);
}

int main(void)
{
	snprintf(root, sizeof(root), "%s/r3p_map_%d",
	         getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
	printf("title mapping\n");

	mode_case("Cobra partial, HDD + disc",   MOCK_COBRA, R3P_MAP_PARTIAL,
	          R3P_SRC_HDD | R3P_SRC_DISC, 2, 1);
	mode_case("Cobra partial, HDD only",     MOCK_COBRA, R3P_MAP_PARTIAL,
	          R3P_SRC_HDD, 1, 0);
	mode_case("Mamba partial, HDD + disc",   MOCK_MAMBA, R3P_MAP_PARTIAL,
	          R3P_SRC_HDD | R3P_SRC_DISC, 2, 1);
	mode_case("HEN per-file, HDD + disc",    MOCK_HEN, R3P_MAP_PER_FILE,
	          R3P_SRC_HDD | R3P_SRC_DISC, 4, 1);
	mode_case("HEN per-file, HDD only",      MOCK_HEN, R3P_MAP_PER_FILE,
	          R3P_SRC_HDD, 2, 0);

	{	/* Tracking buffer only fits one path: map just that one. */
		int before = failures;
		r3p_title_t t;
		begin("per-file, tracking buffer too small", MOCK_HEN);
		r3p_title_init(&t, recbuf, sizeof(HDD "/sub/b.bin") + 4);
		int n = r3p_title_apply(&t, ID, R3P_MAP_PER_FILE, 0, R3P_SRC_HDD | R3P_SRC_DISC);
		CHECK(n == 1 && t.skipped == 3, "count %d skipped %u", n, t.skipped);
		CHECK(mock_mapping_count() == n, "untracked mappings: %d vs %d",
		      mock_mapping_count(), n);
		r3p_title_remove(&t);
		CHECK(mock_mapping_count() == 0, "%d left", mock_mapping_count());
		end(before);
	}

	{	/* Map table fills mid-walk: stop, keep what fit, clean up fully. */
		int before = failures;
		r3p_title_t t;
		begin("per-file, map table fills up", MOCK_HEN);
		mock_set_capacity(3);
		r3p_title_init(&t, recbuf, sizeof(recbuf));
		int n = r3p_title_apply(&t, ID, R3P_MAP_PER_FILE, 0, R3P_SRC_HDD | R3P_SRC_DISC);
		CHECK(n == 3 && t.last_err != 0 && t.skipped == 1,
		      "count %d err 0x%x skipped %u", n, (unsigned)t.last_err, t.skipped);
		r3p_title_remove(&t);
		CHECK(mock_mapping_count() == 0, "%d left", mock_mapping_count());
		end(before);
	}

	{	/* Bad title IDs must never build a path. */
		int before = failures;
		r3p_title_t t;
		begin("rejects bad title IDs", MOCK_COBRA);
		r3p_title_init(&t, recbuf, sizeof(recbuf));
		const char *bad[] = { "../../../", "blus12345", "BLUS1234", "BLUS123456",
		                      "BLUS1234/", "", NULL };
		for (int i = 0; i < 7; i++)
			CHECK(r3p_title_apply(&t, bad[i], R3P_MAP_PARTIAL, 0, R3P_SRC_HDD) == -1,
			      "accepted \"%s\"", bad[i] ? bad[i] : "(null)");
		CHECK(mock_mapping_count() == 0, "%d mappings", mock_mapping_count());
		end(before);
	}

	{	/* No rePatch folder: nothing mapped, not an error. */
		int before = failures;
		r3p_title_t t;
		begin("no rePatch folder for title", MOCK_COBRA);
		r3p_title_init(&t, recbuf, sizeof(recbuf));
		int n = r3p_title_apply(&t, "NPUB30000", R3P_MAP_PARTIAL, 0, R3P_SRC_HDD);
		CHECK(n == 0 && mock_mapping_count() == 0, "count %d, %d mappings",
		      n, mock_mapping_count());
		end(before);
	}

	{	/* Other tools' mappings (webMAN etc.) survive apply + remove. */
		int before = failures;
		r3p_title_t t;
		begin("leaves other mappings alone", MOCK_COBRA);
		mock_add_foreign_mapping("/dev_hdd0/game/NPUB30000", "/dev_usb000/x");
		r3p_title_init(&t, recbuf, sizeof(recbuf));
		r3p_title_apply(&t, ID, R3P_MAP_PARTIAL, 0, R3P_SRC_HDD | R3P_SRC_DISC);
		r3p_title_remove(&t);
		CHECK(mock_has_mapping("/dev_hdd0/game/NPUB30000") && mock_mapping_count() == 1,
		      "foreign mapping lost (%d left)", mock_mapping_count());
		end(before);
	}

	char cmd[600];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	(void)system(cmd);

	printf("%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
	return failures ? 1 : 0;
}
