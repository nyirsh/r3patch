#ifndef R3P_MOCK_LV2_H
#define R3P_MOCK_LV2_H

#include <stdint.h>

typedef enum {
	MOCK_STOCK,        /* no payload: syscall 8 / 35 return ENOSYS        */
	MOCK_COBRA,        /* Cobra 8.5                                       */
	MOCK_MAMBA,        /* Mamba (DO_PARTIAL_MAP_PATH on)                  */
	MOCK_HEN,          /* HEN as of 3.6.0: no "//" fallback               */
	MOCK_HEN_PARTIAL,  /* hypothetical future HEN with "//" fallback      */
} mock_kind_t;

typedef struct {
	mock_kind_t kind;
	int         table_full;     /* every new mapping fails with EKRESOURCE */
	uint64_t    lv1_peek_1337;  /* what an lv1 peek at 0x1337 returns      */
	int         sc8_disabled;   /* PS3MAPI partial disable: sc8 -> ENOSYS  */
} mock_config_t;

void mock_reset(const char *host_root, mock_config_t cfg);
int  mock_mapping_count(void);
int  mock_has_mapping(const char *oldpath);
int  mock_open_dirs(void);
void mock_set_capacity(int max_entries);   /* reset by mock_reset */
void mock_add_foreign_mapping(const char *oldpath, const char *newpath);

#endif
