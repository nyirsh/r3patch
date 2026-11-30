/*
 * r3patch - raw lv2 syscall shim.
 *
 * Uses the raw `sc` instruction so this builds with either the Sony
 * ppu-lv2-gcc toolchain (used by webMAN MOD / henplugin) or PSL1GHT,
 * without depending on cellFs* or sysLv2Fs* wrappers.
 *
 * lv2 ABI: r11 = syscall number, r3..r10 = args, result in r3.
 *
 * Build with -DR3P_HOST_TEST to replace the real syscall with a mock
 * (see tests/mock_lv2.c) so the logic can be tested on a PC.
 */
#ifndef R3P_LV2_SYSCALL_H
#define R3P_LV2_SYSCALL_H

#include <stdint.h>

/* Pointers are 32-bit in PS3 userland but syscalls take 64-bit registers. */
#define R3P_PTR(p) ((uint64_t)(uintptr_t)(p))

#ifdef R3P_HOST_TEST

uint64_t r3p_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3,
                     uint64_t a4, uint64_t a5, uint64_t a6);

#else

static inline uint64_t r3p_syscall(uint64_t num, uint64_t a1, uint64_t a2,
                                   uint64_t a3, uint64_t a4, uint64_t a5,
                                   uint64_t a6)
{
	register uint64_t r3  __asm__("r3")  = a1;
	register uint64_t r4  __asm__("r4")  = a2;
	register uint64_t r5  __asm__("r5")  = a3;
	register uint64_t r6  __asm__("r6")  = a4;
	register uint64_t r7  __asm__("r7")  = a5;
	register uint64_t r8  __asm__("r8")  = a6;
	register uint64_t r9  __asm__("r9")  = 0;
	register uint64_t r10 __asm__("r10") = 0;
	register uint64_t r11 __asm__("r11") = num;

	__asm__ volatile("sc"
		: "+r"(r3), "+r"(r4), "+r"(r5), "+r"(r6), "+r"(r7),
		  "+r"(r8), "+r"(r9), "+r"(r10), "+r"(r11)
		:
		: "r0", "r12", "lr", "ctr", "xer",
		  "cr0", "cr1", "cr5", "cr6", "cr7", "memory");

	return r3;
}

#endif /* R3P_HOST_TEST */

/* lv2 returns a sign-extended 32-bit error code (e.g. 0x80010006). */
#define R3P_SC_RET(x) ((int32_t)(uint32_t)(x))

/* --- syscall numbers ---------------------------------------------------- */

#define R3P_SC_COBRA8     8    /* Cobra / Mamba / HEN multiplexer          */
#define R3P_SC_MAP_PATH   35   /* sys_map_path(old, new[, flags on HEN])   */

#define R3P_SC_FS_OPEN    801
#define R3P_SC_FS_READ    802
#define R3P_SC_FS_WRITE   803
#define R3P_SC_FS_CLOSE   804
#define R3P_SC_FS_OPENDIR 805
#define R3P_SC_FS_READDIR 806
#define R3P_SC_FS_CLOSEDIR 807
#define R3P_SC_FS_STAT    808
#define R3P_SC_FS_MKDIR   811
#define R3P_SC_FS_RMDIR   813
#define R3P_SC_FS_UNLINK  814

#define R3P_O_RDONLY      000000
#define R3P_O_WRONLY      000001
#define R3P_O_CREAT       000100
#define R3P_O_TRUNC       001000

/* sys_fs_stat: st_mode is the first 32-bit field; the struct is 52 bytes
 * (packed) in PSL1GHT, so a 64-byte buffer is always large enough. */
#define R3P_STAT_BUF      64
#define R3P_S_IFMT        0170000
#define R3P_S_IFDIR       0040000
#define R3P_S_IFREG       0100000

/* sys_fs_readdir entry: { u8 d_type; u8 d_namlen; char d_name[256]; } */
typedef struct {
	uint8_t d_type;
	uint8_t d_namlen;
	char    d_name[256];
} r3p_dirent_t;

/* --- syscall 8 opcodes (same values in Cobra 8.5, Mamba and HEN) ------- */

#define R3P_OP_GET_VERSION 0x7000 /* (u32 *out) -> 0 on success            */
#define R3P_OP_IS_HEN      0x1337 /* HEN only: returns 0x1337              */
#define R3P_OP_HEN_REV     0x1339 /* HEN only: returns revision, e.g. 0x360 */
#define R3P_OP_GET_MAMBA   0x7FFF /* Mamba only: returns 0x666             */

#define R3P_IS_HEN_MAGIC   0x1337
#define R3P_MAMBA_MAGIC    0x666

/* --- error codes -------------------------------------------------------- */

#define R3P_ENOSYS   ((int32_t)0x80010003)
#define R3P_ENOENT   ((int32_t)0x80010006)
#define R3P_EEXIST   ((int32_t)0x80010014)

/* HEN-only syscall 35 flags (ignored by Cobra/Mamba, which take 2 args). */
#define R3P_MAPF_HEN_PROTECT      (1u << 2) /* survives unmap; never removable */
#define R3P_MAPF_HEN_MAX_PRIORITY (1u << 3) /* matched before other entries    */

#endif /* R3P_LV2_SYSCALL_H */
