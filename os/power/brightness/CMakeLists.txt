# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS Brightness Control Strip module. Build with the Retro68
# PowerPC toolchain (retroppc). The result, "EncoreOS Brightness Strip", goes in
# the Control Strip Modules folder.
#
# How a module is packaged: a PowerPC code fragment exporting
# ControlStripModule, with the PEF in the data fork, a 'cfrg' resource
# pointing at it, Finder type 'sdev'. The fragment's main must be the
# export (tools/pef-set-main.py), and the file needs its bundle bit for
# the strip to let a copy be dragged out.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSBrightnessStrip C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
add_compile_options(-O2 -Wall -Wno-multichar -Wno-pointer-sign)

set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
add_library(BrightnessStrip SHARED brightness-strip.c ../../wifi/core/wificore.c ../../wifi/core/wifimac.c ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c)
target_include_directories(BrightnessStrip PRIVATE ${B} ${TC})
if(TARGET retrocrt)
    add_dependencies(BrightnessStrip retrocrt)
endif()
set_target_properties(BrightnessStrip PROPERTIES LINK_FLAGS "-Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/brightness-strip.exp")
target_link_libraries(BrightnessStrip ControlStripLib AppearanceLib)

set(OUT "EncoreOS Brightness Strip")
add_custom_command(OUTPUT BrightnessStrip.pef
    COMMAND ${MAKE_PEF} libBrightnessStrip.so -o BrightnessStrip.pef
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/../../wifi/tools/pef-set-main.py BrightnessStrip.pef ControlStripModule
    DEPENDS BrightnessStrip ${CMAKE_CURRENT_SOURCE_DIR}/../../wifi/tools/pef-set-main.py)
add_custom_command(OUTPUT BrightnessStrip.bin
    COMMAND ${REZ} ${CMAKE_CURRENT_SOURCE_DIR}/brightness-strip.r -I${REZ_INCLUDE_PATH}
            -o BrightnessStrip.bin -t sdev -c EnBR --data BrightnessStrip.pef
    DEPENDS BrightnessStrip.pef ${CMAKE_CURRENT_SOURCE_DIR}/brightness-strip.r)
add_custom_target(BrightnessStripModule ALL DEPENDS BrightnessStrip.bin)
