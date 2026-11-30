# r3patch kernel plugin: a flat, self-relocating lv2 blob for Cobra/Mamba's
# /dev_hdd0/boot_plugins_kernel.txt. Built with a stock big-endian ppc64
# gcc, which the vitals-ps3-sdk image has next to PS3DK (../build.sh runs
# this): lv2 uses 64-bit pointers and 64-bit function descriptors, which
# PS3DK's ppu-gcc does not emit.
#
#   make            ../build/r3patch_kernel.bin

CROSS   ?= powerpc64-linux-gnu-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
READELF := $(CROSS)readelf
PYTHON  ?= python3
OUT     ?= ../build

CFLAGS := -m64 -mbig-endian -mabi=elfv1 -fno-pic -fno-pie -mcpu=cell -Os -std=gnu99 \
          -ffreestanding -fno-builtin -nostdinc -isystem $(shell $(CC) -print-file-name=include) \
          -fno-stack-protector -fno-exceptions -fno-asynchronous-unwind-tables \
          -fno-common -ffunction-sections -fdata-sections \
          -msoft-float -mno-altivec -mno-vsx \
          -Wall -Wextra -Werror
LDFLAGS := -m64 -no-pie -nostdlib -nostartfiles -static -T kernel.ld \
           -Wl,--gc-sections -Wl,-q -Wl,--no-relax

OBJS := $(OUT)/k_start.o $(OUT)/k_hook.o $(OUT)/k_main.o $(OUT)/k_kcore.o $(OUT)/k_sfo.o

all: $(OUT)/r3patch_kernel.bin

$(OUT)/r3patch_kernel.bin: $(OUT)/r3patch_kernel.elf ../tools/kernel_check.py
	$(PYTHON) ../tools/kernel_check.py $(READELF) $<
	$(OBJCOPY) -O binary $< $@

$(OUT)/r3patch_kernel.elf: $(OBJS) kernel.ld
	$(CC) $(LDFLAGS) -Wl,--undefined=_start -o $@ $(OBJS)

$(OUT)/k_%.o: %.S | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/k_%.o: %.c kcore.h ../src/sfo.h | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/k_sfo.o: ../src/sfo.c ../src/sfo.h | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT):
	mkdir -p $@

clean:
	rm -f $(OUT)/k_*.o $(OUT)/r3patch_kernel.elf $(OUT)/r3patch_kernel.bin

.PHONY: all clean
