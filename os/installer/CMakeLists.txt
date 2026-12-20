# SPDX-License-Identifier: GPL-2.0-or-later
# Install EncoreOS (Mac OS 9 style installer, run in the live Mac OS). Build
# with a Retro68 toolchain file, e.g.
#   cmake -S os/installer -B build/installer \
#     -DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
cmake_minimum_required(VERSION 3.13)
project(InstallEncoreOS C)
# EncoreBridgeLib (guest/bridge) and the shared pieces of EncoreOS's own
# Mac programs (os/sysapps): encored's install service
set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
set(S ${CMAKE_CURRENT_SOURCE_DIR}/../sysapps)
set(W ${CMAKE_CURRENT_SOURCE_DIR}/../wifi/core)
add_application(InstallEncoreOS installer.c installer.r ${S}/sysapp.c ${W}/wificore.c ${W}/wifimac.c
    ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c
    TYPE "APPL" CREATOR "EnIn")
target_include_directories(InstallEncoreOS PRIVATE ${B} ${TC})
set_target_properties(InstallEncoreOS PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_compile_options(InstallEncoreOS PRIVATE -Wall -Wno-multichar -Wno-pointer-sign)
target_link_libraries(InstallEncoreOS AppearanceLib ControlsLib)
