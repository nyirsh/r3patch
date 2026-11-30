CC     ?= cc
CFLAGS += -std=c99 -Wall -Wextra -Werror -O1 -g -DR3P_HOST_TEST -D_DEFAULT_SOURCE

SRC_H  = $(wildcard ../src/*.h)
COMMON = mock_lv2.c ../src/payload_detect.c ../src/repatch_map.c ../src/manager.c ../src/sfo.c
TESTS  = test_detect test_map test_sfo test_manager

test: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

$(TESTS): %: %.c $(COMMON) mock_lv2.h sfo_build.h $(SRC_H)
	$(CC) $(CFLAGS) -o $@ $< $(COMMON)

clean:
	rm -rf $(TESTS) *.dSYM

.PHONY: test clean
