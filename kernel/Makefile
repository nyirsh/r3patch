# r3patch kernel plugin: a flat, self-relocating lv2 blob for Cobra/Mamba's
# /dev_hdd0/boot_plugins_kernel.txt. Built with a stock big-endian ppc64
# gcc, which the vitals-ps3-sdk image has next to PS3DK (../build.sh runs
# this): lv2 uses 64-bit pointers and 64-bit function descriptors, which
# PS3DK's ppu-gcc does not emit.
#
#   make            ../build/r3patch_kernel.bin, release: writes no log
#   make DEBUG=1    logs start-up, launches, exits and the first redirects
#   make DEBUG=2    as 1, plus every path lv2 opens (slow, the log keeps growing)

CROSS   ?= powerpc64-linux-gnu-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
READELF := $(CROSS)readelf
PYTHON  ?= python3
OUT     ?= ../build
DEBUG   ?= 0
VERSION := $(shell cat ../VERSION)
ifeq ($(filter $(DEBUG),0 1 2),)
$(error DEBUG must be 0, 1 or 2, not '$(DEBUG)')
endif

CFLAGS := -m64 -mbig-endian -mabi=elfv1 -fno-pic -fno-pie -mcpu=cell -Os -std=gnu99 \
          -ffreestanding -fno-builtin -nostdinc -isystem $(shell $(CC) -print-file-name=include) \
          -fno-stack-protector -fno-exceptions -fno-asynchronous-unwind-tables \
          -fno-common -ffunction-sections -fdata-sections \
          -msoft-float -mno-altivec -mno-vsx \
          -Wall -Wextra -Werror -DRK_DEBUG=$(DEBUG) -DRK_VERSION='"$(VERSION)"'
LDFLAGS := -m64 -no-pie -nostdlib -nostartfiles -static -T kernel.ld \
           -Wl,--gc-sections -Wl,-q -Wl,--no-relax

OBJS := $(OUT)/k_start.o $(OUT)/k_hook.o $(OUT)/k_main.o $(OUT)/k_kcore.o $(OUT)/k_sfo.o

all: $(OUT)/r3patch_kernel.bin

$(OUT)/r3patch_kernel.bin: $(OUT)/r3patch_kernel.elf ../tools/kernel_check.py
	$(PYTHON) ../tools/kernel_check.py $(READELF) $<
	$(OBJCOPY) -O binary $< $@
	@# Mamba refuses a plugin whose size isn't a multiple of 8 ("aligned to 8 / 16"):
	@# zeros after the end, which nothing reads
	$(PYTHON) -c 'import sys; f = open(sys.argv[1], "ab"); f.write(bytes(-f.tell() % 16))' $@

$(OUT)/r3patch_kernel.elf: $(OBJS) kernel.ld
	$(CC) $(LDFLAGS) -Wl,--undefined=_start -o $@ $(OBJS)

# The objects depend on the DEBUG and VERSION they were built with: $(CONFIG)
# changes only when one does, so a change rebuilds and building again doesn't
CONFIG := $(OUT)/k_config
$(CONFIG): FORCE | $(OUT)
	@echo 'DEBUG=$(DEBUG) VERSION=$(VERSION)' | cmp -s - $@ || echo 'DEBUG=$(DEBUG) VERSION=$(VERSION)' > $@

$(OUT)/k_%.o: %.S $(CONFIG) | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/k_%.o: %.c kcore.h ../src/sfo.h $(CONFIG) | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT)/k_sfo.o: ../src/sfo.c ../src/sfo.h $(CONFIG) | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT):
	mkdir -p $@

clean:
	rm -f $(OUT)/k_*.o $(CONFIG) $(OUT)/r3patch_kernel.elf $(OUT)/r3patch_kernel.bin

FORCE:
.PHONY: all clean FORCE
