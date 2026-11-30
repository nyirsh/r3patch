/*
 * r3patch - minimal PARAM.SFO reader (pure, no I/O).
 *
 * Format: 20-byte header, then 16-byte index entries; all fields are
 * little-endian, even on the big-endian PS3.
 *   header: magic "\0PSF", version, key_table, data_table, entry_count
 *   entry:  key_off(u16) fmt(u16) len(u32) max_len(u32) data_off(u32)
 */
#ifndef R3P_SFO_H
#define R3P_SFO_H

#include <stddef.h>
#include <stdint.h>

/* Copy the string value of `key` into out (always NUL-terminated).
 * Returns 0 on success, -1 if the SFO is malformed, the key is missing, the
 * value is not a string, or it does not fit. */
int r3p_sfo_get_string(const uint8_t *sfo, size_t len, const char *key,
                       char *out, size_t out_cap);

#endif
