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

# The installer: an app (installer/) in a PKG, carrying the kernel plugin in
# its USRDIR. build.sh builds the plugin (kernel/, into this build directory)
# before this, so the PKG gets whichever DEBUG level was built.
set(R3P_KERNEL_BIN "${CMAKE_CURRENT_BINARY_DIR}/r3patch_kernel.bin")

# The release version, from VERSION (major.minor, each 0 to 99), as vitals:
# R3P_VERSION ("1.0") and R3P_APP_VERSION, PARAM.SFO's ##.## ("01.00")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" R3P_VERSION)
string(STRIP "${R3P_VERSION}" R3P_VERSION)
if(NOT R3P_VERSION MATCHES "^([0-9]|[1-9][0-9])\\.([0-9]|[1-9][0-9])$")
    message(FATAL_ERROR "VERSION holds \"${R3P_VERSION}\"; expected major.minor such as 1.0, "
        "each from 0 to 99 without leading zeros")
endif()
set(R3P_APP_VERSION "0${CMAKE_MATCH_1}.0${CMAKE_MATCH_2}")
string(REGEX REPLACE "^0([0-9][0-9])" "\\1" R3P_APP_VERSION "${R3P_APP_VERSION}")
string(REGEX REPLACE "\\.0([0-9][0-9])$" ".\\1" R3P_APP_VERSION "${R3P_APP_VERSION}")
target_compile_definitions(r3patch PRIVATE R3P_VERSION="${R3P_VERSION}")
configure_file(installer/pkg/sfo.xml.in "${CMAKE_CURRENT_BINARY_DIR}/installer_sfo.xml" @ONLY)
set(R3P_PKG_FILES "${CMAKE_CURRENT_BINARY_DIR}/installer_files")
# ps3_add_pkg only takes the overlay if it exists when this is configured
file(MAKE_DIRECTORY "${R3P_PKG_FILES}/USRDIR")

add_executable(r3patch-installer
    installer/main.c
    installer/boot_list.c)
target_compile_features(r3patch-installer PRIVATE c_std_11)
target_compile_options(r3patch-installer PRIVATE -Os -Wall -Wextra -Werror)
target_compile_definitions(r3patch-installer PRIVATE R3P_VERSION="${R3P_VERSION}")
target_link_libraries(r3patch-installer PRIVATE
    rsx gcm_sys sysutil fs_stub rt lv2)
ps3_add_self(r3patch-installer)

add_custom_command(
    OUTPUT "${R3P_PKG_FILES}/USRDIR/r3patch_kernel.bin"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${R3P_PKG_FILES}/USRDIR"
    COMMAND "${CMAKE_COMMAND}" -E copy "${R3P_KERNEL_BIN}" "${R3P_PKG_FILES}/USRDIR/r3patch_kernel.bin"
    DEPENDS "${R3P_KERNEL_BIN}"
    COMMENT "r3patch-installer: the kernel plugin into the package"
    VERBATIM)

ps3_add_pkg(r3patch-installer
    TITLE "r3patch installer"
    CONTENTID "UP0001-RPAT00001_00-R3PATCHINSTALLER"
    ICON "${CMAKE_CURRENT_SOURCE_DIR}/installer/pkg/ICON0.PNG"
    SFOXML "${CMAKE_CURRENT_BINARY_DIR}/installer_sfo.xml"
    PKGFILES "${R3P_PKG_FILES}")
# ps3_add_pkg's command doesn't know the overlay's files: rebuild the PKG when
# the plugin changes
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/r3patch-installer.pkg" APPEND
    DEPENDS "${R3P_PKG_FILES}/USRDIR/r3patch_kernel.bin")
