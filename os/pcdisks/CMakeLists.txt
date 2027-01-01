# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS Disks: a background-only PowerPC application for the Extensions
# folder that puts the PC's own disks on the Mac OS desktop (AppleShare
# volumes served by netatalk on the PC; host/encored/src/pcdisks.rs).
# Build with Retro68's retroppc toolchain.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSDisks C)
set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
set(W ${CMAKE_CURRENT_SOURCE_DIR}/../wifi/core)
add_application(EncoreOSDisks
    TYPE appe CREATOR EnDk
    FILES pcdisks.c programs.c appletalk.c printer.c core/afpmount.c ${W}/wificore.c ${W}/wifimac.c ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c
    pcdisks.r)
target_include_directories(EncoreOSDisks PRIVATE ${B} ${TC})
set_target_properties(EncoreOSDisks PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_compile_options(EncoreOSDisks PRIVATE -O2 -Wall -Wno-multichar -Wno-pointer-sign)
target_link_libraries(EncoreOSDisks AppearanceLib ControlsLib SoundLib PowerMgrLib IconServicesLib)
