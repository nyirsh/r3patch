/*
 * r3patch kernel plugin - logic. See kcore.h.
 */
#include "kcore.h"

size_t rk_strlen(const char *s)
{
	size_t n = 0;
	while (s[n]) n++;
	return n;
}

int rk_starts(const char *s, const char *prefix)
{
	while (*prefix)
		if (*s++ != *prefix++) return 0;
	return 1;
}

int rk_streq(const char *a, const char *b)
{
	while (*a && *a == *b) a++, b++;
	return *a == *b;
}

static int cat(char *dst, size_t *len, size_t cap, const char *src, size_t n)
{
	if (*len + n + 1 > cap) return -1;
	for (size_t i = 0; i < n; i++) dst[*len + i] = src[i];
	*len += n;
	dst[*len] = 0;
	return 0;
}

int rk_title_id_valid(const char *id)
{
	for (int i = 0; i < 9; i++) {
		char c = id[i];
		if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return 0;
	}
	return id[9] == 0;
}

static const char *skip_double_slash(const char *p)
{
	return (p[0] == '/' && p[1] == '/') ? p + 1 : p;
}

rk_launch_t rk_classify_launch(const char *path, char id[10])
{
	id[0] = 0;
	if (!path) return RK_LAUNCH_OTHER;
	path = skip_double_slash(path);

	if (rk_streq(path, RK_VSH_SELF)) return RK_LAUNCH_VSH;

	if (rk_starts(path, RK_HDD_GAME)) {
		const char *p = path + sizeof(RK_HDD_GAME) - 1;
		int i;
		for (i = 0; i < 9 && p[i]; i++) id[i] = p[i];
		id[i] = 0;
		if (i < 9 || p[9] != '/' || !rk_title_id_valid(id)) {
			id[0] = 0;
			return RK_LAUNCH_OTHER;
		}
		return RK_LAUNCH_HDD;
	}

	if (rk_starts(path, RK_DISC_GAME)) return RK_LAUNCH_DISC;
	return RK_LAUNCH_OTHER;
}

void rk_state_set(rk_state_t *s, const char *id, int disc)
{
	size_t n = 0;
	for (int i = 0; i < 10; i++) s->id[i] = id[i];
	s->disc = disc;
	s->hdd_usr[0] = 0;
	cat(s->hdd_usr, &n, sizeof(s->hdd_usr), RK_HDD_GAME, sizeof(RK_HDD_GAME) - 1);
	cat(s->hdd_usr, &n, sizeof(s->hdd_usr), id, 9);
	cat(s->hdd_usr, &n, sizeof(s->hdd_usr), "/USRDIR/", 8);
	s->hdd_usr_len = n;
}

int rk_title_dir(const char *id, char *out, size_t cap)
{
	size_t n = 0;
	if (cap) out[0] = 0;
	if (cat(out, &n, cap, RK_ROOT, sizeof(RK_ROOT) - 1)) return -1;
	return cat(out, &n, cap, id, 9);
}

const char *rk_rest(const rk_state_t *s, const char *path)
{
	const char *rest;

	if (!s->active || !path || path[0] != '/') return 0;
	path = skip_double_slash(path);

	if (rk_starts(path, s->hdd_usr))
		rest = path + s->hdd_usr_len;
	else if (s->disc && rk_starts(path, RK_DISC_USR))
		rest = path + sizeof(RK_DISC_USR) - 1;
	else
		return 0;
	return rest[0] ? rest : 0;
}

int rk_candidate(const rk_state_t *s, const char *path, char *out, size_t cap)
{
	const char *rest = rk_rest(s, path);
	size_t n = 0;

	if (!rest) return 0;
	if (cat(out, &n, cap, RK_ROOT, sizeof(RK_ROOT) - 1) ||
	    cat(out, &n, cap, s->id, 9) ||
	    cat(out, &n, cap, "/", 1) ||
	    cat(out, &n, cap, rest, rk_strlen(rest)))
		return 0;
	return 1;
}

/* --- hook instructions ---------------------------------------------------- */

int rk_make_b(uint64_t from, uint64_t to, uint32_t lk, uint32_t *out)
{
	int64_t d = (int64_t)(to - from);
	if (d < -0x2000000 || d >= 0x2000000 || (d & 3)) return 0;
	*out = 0x48000000u | ((uint32_t)d & 0x03FFFFFCu) | (lk & 1);
	return 1;
}

int rk_is_prologue(uint32_t insn)
{
	if ((insn & 0xFFFF0003u) == 0xF8210001u) return 1; /* stdu r1,-x(r1) */
	if (insn == 0x7C0802A6u) return 1;                 /* mflr r0        */
	return 0;
}

int rk_relocate_first(uint32_t insn, uint64_t from, uint64_t to, uint32_t *out)
{
	if ((insn >> 26) == 18) {               /* b / bl */
		if (insn & 2) { *out = insn; return 1; } /* absolute */
		int64_t off = (int64_t)((int32_t)((insn & 0x03FFFFFCu) << 6) >> 6);
		return rk_make_b(to, from + (uint64_t)off, insn & 1, out);
	}
	if (rk_is_prologue(insn)) { *out = insn; return 1; }
	return 0;
}
