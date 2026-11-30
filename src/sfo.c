/*
 * r3patch - minimal PARAM.SFO reader. Every offset is bounds-checked, since
 * the file comes from a disc or an ISO.
 */
#include "sfo.h"

#define SFO_HEADER   20
#define SFO_ENTRY    16
#define FMT_UTF8S    0x0004 /* utf-8, not NUL-terminated */
#define FMT_UTF8     0x0204 /* utf-8, NUL-terminated     */

static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
	       ((uint32_t)p[3] << 24);
}

/* Compare the NUL-terminated key at sfo[off] (bounded by len) with key. */
static int key_eq(const uint8_t *sfo, size_t len, size_t off, const char *key)
{
	size_t i = 0;
	for (;;) {
		if (off + i >= len) return 0;
		if ((char)sfo[off + i] != key[i]) return 0;
		if (key[i] == 0) return 1;
		i++;
	}
}

int r3p_sfo_get_string(const uint8_t *sfo, size_t len, const char *key,
                       char *out, size_t out_cap)
{
	if (!sfo || !key || !out || out_cap == 0) return -1;
	out[0] = 0;
	if (len < SFO_HEADER) return -1;
	if (sfo[0] != 0 || sfo[1] != 'P' || sfo[2] != 'S' || sfo[3] != 'F') return -1;

	uint32_t key_table  = le32(sfo + 8);
	uint32_t data_table = le32(sfo + 12);
	uint32_t count      = le32(sfo + 16);

	if (key_table > len || data_table > len) return -1;
	if (count > (len - SFO_HEADER) / SFO_ENTRY) return -1;

	for (uint32_t i = 0; i < count; i++) {
		const uint8_t *e = sfo + SFO_HEADER + (size_t)i * SFO_ENTRY;
		size_t koff = (size_t)key_table + le16(e);
		if (!key_eq(sfo, len, koff, key)) continue;

		uint32_t fmt = le16(e + 2);
		uint32_t vlen = le32(e + 4);
		size_t voff = (size_t)data_table + le32(e + 12);
		if (fmt != FMT_UTF8 && fmt != FMT_UTF8S) return -1;
		if (voff > len || vlen > len - voff) return -1;

		/* Stop at the first NUL; FMT_UTF8 values count it in vlen. */
		size_t n = 0;
		while (n < vlen && sfo[voff + n] != 0) n++;
		if (n + 1 > out_cap) return -1;
		for (size_t j = 0; j < n; j++) out[j] = (char)sfo[voff + j];
		out[n] = 0;
		return 0;
	}
	return -1;
}
