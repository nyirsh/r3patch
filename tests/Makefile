CC     ?= cc
CFLAGS += -std=c99 -Wall -Wextra -Werror -O1 -g -DR3P_HOST_TEST -D_DEFAULT_SOURCE

SRC_H  = $(wildcard ../src/*.h)
COMMON = mock_lv2.c ../src/payload_detect.c ../src/repatch_map.c ../src/manager.c ../src/sfo.c
TESTS  = test_detect test_map test_sfo test_manager test_kcore test_boot_list

test: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

$(filter-out test_kcore test_boot_list,$(TESTS)): %: %.c $(COMMON) mock_lv2.h sfo_build.h $(SRC_H)
	$(CC) $(CFLAGS) -o $@ $< $(COMMON)

# The kernel plugin's logic: no lv2 calls, so no mock.
test_kcore: test_kcore.c ../kernel/kcore.c ../kernel/kcore.h
	$(CC) $(CFLAGS) -o $@ $< ../kernel/kcore.c

# The installer's boot list editing: plain C, no lv2 either.
test_boot_list: test_boot_list.c ../installer/boot_list.c ../installer/boot_list.h
	$(CC) $(CFLAGS) -o $@ $< ../installer/boot_list.c

clean:
	rm -rf $(TESTS) *.dSYM

.PHONY: test clean
