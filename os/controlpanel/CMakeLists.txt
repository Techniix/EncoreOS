# SPDX-License-Identifier: GPL-2.0-or-later
# The EncoreOS control panel (an application-style control panel, file
# type 'APPC', like Mac OS 9's Appearance). Build with a Retro68 toolchain.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSPanel C)
# EncoreBridgeLib (guest/bridge) to tell encored about changes at once
set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
add_application(EncoreOSPanel encoreos-cp.c ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c
    TYPE "APPC" CREATOR "EnCP")
target_include_directories(EncoreOSPanel PRIVATE ${B} ${TC})
set_target_properties(EncoreOSPanel PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_link_libraries(EncoreOSPanel AppearanceLib ControlsLib)
