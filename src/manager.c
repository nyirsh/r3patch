/*
 * r3patch - which titles are mapped, and when (see manager.h).
 */
#include "manager.h"
#include "sfo.h"

static void mem_zero(void *p, size_t n)
{
	uint8_t *b = p;
	while (n--) *b++ = 0;
}

static int mem_eq(const void *a, const void *b, size_t n)
{
	const uint8_t *x = a, *y = b;
	while (n--) if (*x++ != *y++) return 0;
	return 1;
}

void r3p_mgr_init(r3p_mgr_t *m, r3p_map_mode_t mode, uint32_t map_flags)
{
	mem_zero(m, sizeof(*m));
	m->mode = mode;
	m->map_flags = map_flags;
	r3p_title_init(&m->disc, m->disc_rec, sizeof(m->disc_rec));
}

/* --- HDD titles ----------------------------------------------------------- */

void r3p_mgr_clear_hdd(r3p_mgr_t *m)
{
	for (uint32_t i = 0; i < m->n_hdd; i++)
		r3p_title_remove(&m->hdd[i]);
	m->n_hdd = 0;
	m->hdd_dropped = 0;
	m->arena_used = 0;
}

int r3p_mgr_scan_hdd(r3p_mgr_t *m)
{
	int32_t fd = -1;
	r3p_dirent_t ent;
	uint64_t nread;

	r3p_mgr_clear_hdd(m);

	if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_OPENDIR, R3P_PTR(R3P_ROOT), R3P_PTR(&fd),
	                           0, 0, 0, 0)) != 0)
		return 0;

	for (;;) {
		nread = 0;
		if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_READDIR, (uint64_t)(uint32_t)fd,
		                           R3P_PTR(&ent), R3P_PTR(&nread), 0, 0, 0)) != 0 ||
		    nread == 0)
			break;
		ent.d_name[sizeof(ent.d_name) - 1] = 0;
		if (!r3p_title_id_valid(ent.d_name)) continue; /* skips ., .., junk */

		if (m->n_hdd >= R3P_MAX_TITLES || m->arena_used >= R3P_HDD_ARENA) {
			m->hdd_dropped++;
			continue;
		}

		/* Lend the rest of the arena, then keep only what was used. */
		r3p_title_t *t = &m->hdd[m->n_hdd];
		r3p_title_init(t, m->arena + m->arena_used, R3P_HDD_ARENA - m->arena_used);
		r3p_title_apply(t, ent.d_name, m->mode, m->map_flags, R3P_SRC_HDD);
		/* A title with nothing mapped (empty folder, map table full) needs
		 * no slot: there is nothing to remove later. */
		if (t->count == 0) continue;
		t->rec_cap = t->rec_used;
		m->arena_used += t->rec_used;
		m->n_hdd++;
	}

	r3p_syscall(R3P_SC_FS_CLOSEDIR, (uint64_t)(uint32_t)fd, 0, 0, 0, 0, 0);
	return (int)m->n_hdd;
}

/* --- disc ----------------------------------------------------------------- */

static int read_disc_id(r3p_mgr_t *m, char out[10])
{
	int32_t fd;
	uint64_t n = 0;
	char id[16];

	out[0] = 0;
	if (R3P_SC_RET(r3p_syscall(R3P_SC_FS_OPEN, R3P_PTR(R3P_DISC_SFO), R3P_O_RDONLY,
	                           R3P_PTR(&fd), 0, 0, 0)) != 0)
		return -1;
	int32_t ret = R3P_SC_RET(r3p_syscall(R3P_SC_FS_READ, (uint64_t)(uint32_t)fd,
	                                     R3P_PTR(m->sfo), sizeof(m->sfo),
	                                     R3P_PTR(&n), 0, 0));
	r3p_syscall(R3P_SC_FS_CLOSE, (uint64_t)(uint32_t)fd, 0, 0, 0, 0, 0);
	if (ret != 0) return -1;

	if (r3p_sfo_get_string(m->sfo, (size_t)n, "TITLE_ID", id, sizeof(id)) != 0 ||
	    !r3p_title_id_valid(id))
		return -1;
	for (int i = 0; i < 10; i++) out[i] = id[i];
	return 0;
}

int r3p_mgr_poll_disc(r3p_mgr_t *m)
{
	uint8_t st[R3P_STAT_BUF];
	char id[10];

	mem_zero(st, sizeof(st));
	int present = R3P_SC_RET(r3p_syscall(R3P_SC_FS_STAT, R3P_PTR(R3P_DISC_SFO),
	                                     R3P_PTR(st), 0, 0, 0, 0)) == 0;

	/* Cheap path: same presence and same stat as last time. Every
	 * R3P_DISC_REREAD polls the SFO is read anyway, in case a disc swap
	 * happened between two polls and the new SFO has identical metadata. */
	int forced = (++m->polls % R3P_DISC_REREAD) == 0;
	if (present == m->disc_present && (!present || mem_eq(st, m->disc_stat, sizeof(st))) &&
	    !forced)
		return 0;

	m->disc_present = present;
	for (size_t i = 0; i < sizeof(st); i++) m->disc_stat[i] = st[i];

	if (!present || read_disc_id(m, id) != 0) id[0] = 0;

	int same = mem_eq(id, m->disc_id, 10) || (id[0] == 0 && m->disc_id[0] == 0);
	if (same) return 0;

	r3p_title_remove(&m->disc);
	for (int i = 0; i < 10; i++) m->disc_id[i] = id[i];
	if (id[0])
		r3p_title_apply(&m->disc, id, m->mode, m->map_flags, R3P_SRC_DISC);
	return 1;
}

void r3p_mgr_clear_all(r3p_mgr_t *m)
{
	r3p_mgr_clear_hdd(m);
	r3p_title_remove(&m->disc);
	m->disc_id[0] = 0;
	m->disc_present = 0;
}
