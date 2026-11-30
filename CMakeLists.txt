cmake_minimum_required(VERSION 3.20)
project(r3patch C)

# Built with PS3DK (https://github.com/FirebirdTA01/PS3DK), e.g. from the
# vitals-ps3-sdk image: see build.sh. Host tests live in tests/ (make -C tests).

include(ps3-self)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_executable(r3patch
    src/main.c
    src/payload_detect.c
    src/repatch_map.c
    src/manager.c
    src/sfo.c
    src/log.c)

target_compile_options(r3patch PRIVATE
    -Os -Wall -Wextra -Werror
    -ffunction-sections -fdata-sections)
target_link_options(r3patch PRIVATE -Wl,--gc-sections)

# liblv2: sysThreadCreate and friends, imported from the system's
# sysPrxForUser (already loaded in VSH) rather than PS3DK's librt wrappers.
target_link_libraries(r3patch PRIVATE lv2)

# The module laid out as a console loads it (as vitals' vitals_add_prx does).
# PS3DK's own lv2-prx.ld makes one read-write-execute segment, which a 4.93
# Cobra kernel refuses to load. cmake/r3patch-prx.ld splits code and data;
# that needs the vitals-ps3-sdk image's patched prx-gen.
set(R3P_PRX_LD "${CMAKE_CURRENT_SOURCE_DIR}/cmake/r3patch-prx.ld")
set(_PS3_PRX_SKIP_LINK_FLAGS TRUE)
target_link_options(r3patch PRIVATE
    "-specs=${PS3DK}/ppu/lib/lv2-prx.specs"
    "-nostartfiles"
    "-Wl,-q"
    "-Wl,-T,${R3P_PRX_LD}")
target_link_libraries(r3patch PRIVATE "${PS3DK}/ppu/lib/lv2-prx-crt.o")
set_property(TARGET r3patch APPEND PROPERTY LINK_DEPENDS "${R3P_PRX_LD}")

set(R3P_PRX "${CMAKE_CURRENT_BINARY_DIR}/r3patch.prx")
ps3_add_prx(r3patch OUTPUT "${R3P_PRX}")

# Sony's ELF flags and a check of the two segments (tools/ps3_hw_layout.py),
# then both containers from the result: r3patch.sprx (real-signed) and
# r3patch.fake.sprx (fself).
add_custom_command(TARGET r3patch POST_BUILD
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/ps3_hw_layout.py" "${R3P_PRX}"
    COMMAND "${PS3_TOOL_make_sprx}" "${R3P_PRX}" "${CMAKE_CURRENT_BINARY_DIR}/r3patch.sprx"
    COMMAND "${PS3_TOOL_fself}" "${R3P_PRX}" "${CMAKE_CURRENT_BINARY_DIR}/r3patch.fake.sprx"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/r3patch.sprx" "${CMAKE_CURRENT_BINARY_DIR}/r3patch.fake.sprx"
    COMMENT "r3patch: layout checked, signed"
    VERBATIM)
