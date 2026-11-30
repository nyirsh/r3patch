/*
 * r3patch installer - boot_plugins_kernel.txt's editing, apart from the file
 * system (main.c reads and writes the file), so it can be tested on the host.
 * After vitals' boot_plugins.c.
 */
#ifndef R3P_BOOT_LIST_H
#define R3P_BOOT_LIST_H

#include <stddef.h>

/* Cobra loads at most this many kernel plugins from the list. */
#define BOOT_LIST_MAX 5

/*
 * current (length bytes, the file as it is; may be empty) with every line
 * that is exactly plugin taken out and, if add, plugin added as the last line.
 * Blank lines are dropped, surrounding spaces trimmed, the file's line ending
 * (\n or \r\n) kept. *edited is malloc'd and NUL-terminated; *had says whether
 * plugin was there; *others counts the other (non-blank) lines.
 * Returns 0, or -1 if out of memory.
 */
int boot_list_edit(const char *current, size_t length, const char *plugin, int add,
                   char **edited, size_t *edited_length, int *had, int *others);

#endif
