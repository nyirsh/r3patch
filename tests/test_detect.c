/*
 * Host tests for src/payload_detect.c against the mock lv2 in mock_lv2.c.
 * Run with: make -C tests
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mock_lv2.h"
#include "../src/payload_detect.h"

static int failures;
static char root[512];

#define CHECK(cond, ...) do { if (!(cond)) { failures++; \
	printf("    FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int host_exists(const char *lv2path)
{
	char h[1024];
	struct stat st;
	snprintf(h, sizeof(h), "%s%s", root, lv2path);
	return stat(h, &st) == 0;
}

static void fresh_root(void)
{
	char cmd[1100];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s' && mkdir -p '%s/dev_hdd0/tmp'", root, root);
	if (system(cmd) != 0) { perror("setup"); exit(2); }
}

static void run(const char *name, mock_config_t cfg,
                r3p_payload_t want_payload, r3p_map_mode_t want_mode, int want_ret)
{
	r3p_env_t env;
	printf("  %-38s", name);
	fresh_root();
	mock_reset(root, cfg);

	int ret = r3p_detect(&env);
	int before = failures;

	CHECK(env.payload == want_payload, "payload %s, want %s",
	      r3p_payload_name(env.payload), r3p_payload_name(want_payload));
	CHECK(env.mode == want_mode, "mode %s, want %s",
	      r3p_map_mode_name(env.mode), r3p_map_mode_name(want_mode));
	CHECK(ret == want_ret, "ret %d, want %d", ret, want_ret);
	CHECK(mock_mapping_count() == 0, "%d mapping(s) left behind", mock_mapping_count());
	CHECK(!host_exists(R3P_PROBE_FILE), "probe file left behind");
	CHECK(!host_exists(R3P_PROBE_DIR), "probe dir left behind");
	if ((cfg.kind == MOCK_HEN || cfg.kind == MOCK_HEN_PARTIAL) && !cfg.sc8_disabled)
		CHECK(env.hen_rev == 0x0360, "hen_rev 0x%x", env.hen_rev);

	if (failures == before)
		printf("ok   (%s, %s)\n", r3p_payload_name(env.payload), r3p_map_mode_name(env.mode));
}

int main(void)
{
	snprintf(root, sizeof(root), "%s/r3p_test_%d",
	         getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());

	printf("payload detection + partial-map probe\n");

	run("stock firmware",       (mock_config_t){MOCK_STOCK, 0, 0, 0},
	    R3P_PAYLOAD_NONE,  R3P_MAP_NONE,     -1);
	run("Cobra 8.5",            (mock_config_t){MOCK_COBRA, 0, 0xDEADBEEF, 0},
	    R3P_PAYLOAD_COBRA, R3P_MAP_PARTIAL,   0);
	run("Mamba",                (mock_config_t){MOCK_MAMBA, 0, 0xDEADBEEF, 0},
	    R3P_PAYLOAD_MAMBA, R3P_MAP_PARTIAL,   0);
	run("HEN 3.6.0",            (mock_config_t){MOCK_HEN, 0, 0, 0},
	    R3P_PAYLOAD_HEN,   R3P_MAP_PER_FILE,  0);
	run("future HEN w/ partial", (mock_config_t){MOCK_HEN_PARTIAL, 0, 0, 0},
	    R3P_PAYLOAD_HEN,   R3P_MAP_PARTIAL,   0);
	run("Cobra, map table full", (mock_config_t){MOCK_COBRA, 1, 0xDEADBEEF, 0},
	    R3P_PAYLOAD_COBRA, R3P_MAP_NONE,     -1);
	run("Cobra, syscall 8 disabled", (mock_config_t){MOCK_COBRA, 0, 0xDEADBEEF, 1},
	    R3P_PAYLOAD_NONE,  R3P_MAP_PARTIAL,   0);
	run("HEN, syscall 8 disabled", (mock_config_t){MOCK_HEN, 0, 0, 1},
	    R3P_PAYLOAD_NONE,  R3P_MAP_PER_FILE,  0);
	/* lv1 peek at 0x1337 happens to return 0x1337: misnamed as HEN, but the
	 * probe still picks the right mode. */
	run("Cobra, peek collides with 0x1337", (mock_config_t){MOCK_COBRA, 0, 0x1337, 0},
	    R3P_PAYLOAD_HEN,   R3P_MAP_PARTIAL,   0);

	/* A stale file at the "missing" target must not cause a false PARTIAL. */
	{
		printf("  %-38s", "HEN, stale file at missing target");
		fresh_root();
		mock_reset(root, (mock_config_t){MOCK_HEN, 0, 0, 0});
		char cmd[1200];
		snprintf(cmd, sizeof(cmd), "mkdir -p '%s%s' && touch '%s%s/probe.bin'",
		         root, R3P_PROBE_MISSING, root, R3P_PROBE_MISSING);
		if (system(cmd) != 0) { perror("setup"); return 2; }
		r3p_env_t env;
		r3p_detect(&env);
		int before = failures;
		CHECK(env.mode == R3P_MAP_PER_FILE, "mode %s", r3p_map_mode_name(env.mode));
		if (failures == before) printf("ok   (stale file removed first)\n");
	}

	char cmd[600];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	(void)system(cmd);

	printf("%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
	return failures ? 1 : 0;
}
