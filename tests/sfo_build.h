/* Test helper: build a minimal PARAM.SFO with string entries. */
#ifndef R3P_SFO_BUILD_H
#define R3P_SFO_BUILD_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void sfo_le16(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; }
static void sfo_le32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

/* keys/vals: n pairs. Returns total size written to out. */
static size_t sfo_build(uint8_t *out, size_t cap, const char **keys,
                        const char **vals, uint32_t n)
{
	size_t key_table = 20 + 16 * n, kt = 0, dt = 0;
	for (uint32_t i = 0; i < n; i++) kt += strlen(keys[i]) + 1;
	kt = (kt + 3) & ~(size_t)3;
	size_t data_table = key_table + kt;
	memset(out, 0, cap);
	memcpy(out, "\0PSF", 4);
	sfo_le32(out + 4, 0x0101);
	sfo_le32(out + 8, (uint32_t)key_table);
	sfo_le32(out + 12, (uint32_t)data_table);
	sfo_le32(out + 16, n);
	size_t ko = 0;
	for (uint32_t i = 0; i < n; i++) {
		uint8_t *e = out + 20 + 16 * i;
		size_t vl = strlen(vals[i]) + 1, vmax = (vl + 3) & ~(size_t)3;
		sfo_le16(e, (uint32_t)ko);
		sfo_le16(e + 2, 0x0204);
		sfo_le32(e + 4, (uint32_t)vl);
		sfo_le32(e + 8, (uint32_t)vmax);
		sfo_le32(e + 12, (uint32_t)dt);
		memcpy(out + key_table + ko, keys[i], strlen(keys[i]) + 1);
		memcpy(out + data_table + dt, vals[i], vl);
		ko += strlen(keys[i]) + 1;
		dt += vmax;
	}
	return data_table + dt;
}

#endif
