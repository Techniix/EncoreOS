# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS Linux Windows: Linux apps' windows as Mac OS 9 windows (stage 1
# of docs/design/seamless-linux-apps.md). Build with the Retro68 PowerPC
# toolchain (retroppc).
cmake_minimum_required(VERSION 3.13)
project(EncoreOSLinuxWindows C)
set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
set(W ${CMAKE_CURRENT_SOURCE_DIR}/../../wifi/core)
add_application(LinuxWindows linux-windows.c linux-windows.r getapps.c ../core/lacore.c ${W}/wificore.c ${W}/wifimac.c
    ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c
    TYPE "APPL" CREATOR "EnLW")
target_include_directories(LinuxWindows PRIVATE ${B} ${TC})
set_target_properties(LinuxWindows PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_compile_options(LinuxWindows PRIVATE -Wall -Wno-multichar -Wno-pointer-sign)
target_link_libraries(LinuxWindows AppearanceLib ControlsLib)
