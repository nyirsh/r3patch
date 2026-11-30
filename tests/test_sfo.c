/* Host tests for src/sfo.c. */
#include <stdio.h>
#include <string.h>

#include "sfo_build.h"
#include "../src/sfo.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; \
	printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
	uint8_t sfo[1024];
	char out[32];
	const char *keys[] = { "APP_VER", "CATEGORY", "TITLE", "TITLE_ID" };
	const char *vals[] = { "01.00", "DG", "Some Game", "BLUS12345" };
	size_t n = sfo_build(sfo, sizeof(sfo), keys, vals, 4);

	printf("PARAM.SFO reader\n");

	CHECK(r3p_sfo_get_string(sfo, n, "TITLE_ID", out, sizeof(out)) == 0 &&
	      strcmp(out, "BLUS12345") == 0, "TITLE_ID -> \"%s\"", out);
	CHECK(r3p_sfo_get_string(sfo, n, "TITLE", out, sizeof(out)) == 0 &&
	      strcmp(out, "Some Game") == 0, "TITLE -> \"%s\"", out);
	CHECK(r3p_sfo_get_string(sfo, n, "TITLE_I", out, sizeof(out)) == -1,
	      "prefix of a key matched");
	CHECK(r3p_sfo_get_string(sfo, n, "NOPE", out, sizeof(out)) == -1, "missing key found");
	CHECK(r3p_sfo_get_string(sfo, n, "TITLE_ID", out, 9) == -1, "value overflowed out");

	/* Truncated at every length: never crash, never succeed with garbage. */
	int bad = 0;
	for (size_t len = 0; len < n; len++) {
		int r = r3p_sfo_get_string(sfo, len, "TITLE_ID", out, sizeof(out));
		if (r == 0 && strcmp(out, "BLUS12345") != 0) bad++;
	}
	CHECK(bad == 0, "%d truncated reads returned garbage", bad);

	/* Corrupted header fields. */
	uint8_t c[1024];
	memcpy(c, sfo, n); c[1] = 'X';
	CHECK(r3p_sfo_get_string(c, n, "TITLE_ID", out, sizeof(out)) == -1, "bad magic accepted");
	memcpy(c, sfo, n); sfo_le32(c + 16, 0x7fffffff);
	CHECK(r3p_sfo_get_string(c, n, "TITLE_ID", out, sizeof(out)) == -1, "huge count accepted");
	memcpy(c, sfo, n); sfo_le32(c + 12, 0xfffffff0);
	CHECK(r3p_sfo_get_string(c, n, "TITLE_ID", out, sizeof(out)) == -1, "bad data table accepted");
	memcpy(c, sfo, n); sfo_le32(c + 20 + 16 * 3 + 12, 0xfffffff0);
	CHECK(r3p_sfo_get_string(c, n, "TITLE_ID", out, sizeof(out)) == -1, "bad data offset accepted");
	memcpy(c, sfo, n); sfo_le16(c + 20 + 16 * 3 + 2, 0x0404);
	CHECK(r3p_sfo_get_string(c, n, "TITLE_ID", out, sizeof(out)) == -1, "integer read as string");

	printf("%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
	return failures ? 1 : 0;
}
