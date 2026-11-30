/*
 * Host tests for the installer's boot_plugins_kernel.txt editing
 * (installer/boot_list.c).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../installer/boot_list.h"

static int fails;

#define CHECK(cond) do { if (!(cond)) { \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); fails++; } } while (0)

#define P "/dev_hdd0/plugins/r3patch_kernel.bin"

/* edit and compare with want; had and others as expected */
static void expect(const char *in, int add, const char *want, int want_had, int want_others)
{
	char *out = NULL;
	size_t n = 0;
	int had = -1, others = -1;
	CHECK(boot_list_edit(in, strlen(in), P, add, &out, &n, &had, &others) == 0);
	if (!out) return;
	if (strcmp(out, want) != 0 || n != strlen(want))
		printf("  got [%s] want [%s]\n", out, want);
	CHECK(strcmp(out, want) == 0 && n == strlen(want));
	CHECK(had == want_had);
	CHECK(others == want_others);
	free(out);
}

int main(void)
{
	/* a missing or empty list */
	expect("", 1, P "\n", 0, 0);
	expect("", 0, "", 0, 0);

	/* added after the others, kept as they are */
	expect("/dev_hdd0/plugins/a.bin\n", 1, "/dev_hdd0/plugins/a.bin\n" P "\n", 0, 1);
	expect("/dev_hdd0/plugins/a.bin", 1, "/dev_hdd0/plugins/a.bin\n" P "\n", 0, 1);

	/* already there: not twice; moved last */
	expect(P "\n/x.bin\n", 1, "/x.bin\n" P "\n", 1, 1);
	expect(P "\n" P "\n", 1, P "\n", 1, 0);

	/* removed, the rest kept */
	expect("/x.bin\n" P "\n/y.bin\n", 0, "/x.bin\n/y.bin\n", 1, 2);
	expect("/x.bin\n", 0, "/x.bin\n", 0, 1);

	/* CRLF kept, spaces and blank lines tidied, a near miss isn't ours */
	expect("/x.bin\r\n\r\n  " P "  \r\n", 1, "/x.bin\r\n" P "\r\n", 1, 1);
	expect(P ".bak\n", 1, P ".bak\n" P "\n", 0, 1);

	/* a full list: the count the installer refuses on */
	expect("/1\n/2\n/3\n/4\n/5\n", 0, "/1\n/2\n/3\n/4\n/5\n", 0, BOOT_LIST_MAX);

	if (fails) {
		printf("test_boot_list: %d failure(s)\n", fails);
		return 1;
	}
	printf("test_boot_list: ok\n");
	return 0;
}
