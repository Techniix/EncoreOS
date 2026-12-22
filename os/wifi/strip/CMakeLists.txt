# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS Wi-Fi Control Strip module (README.md). Build with the Retro68
# PowerPC toolchain (retroppc). The result, "EncoreOS Wi-Fi Strip", goes in
# the Control Strip Modules folder.
#
# How a module is packaged: a PowerPC code fragment exporting
# ControlStripModule, with the PEF in the data fork, a 'cfrg' resource
# pointing at it, Finder type 'sdev'. The fragment's main must be the
# export (tools/pef-set-main.py), and the file needs its bundle bit for
# the strip to let a copy be dragged out.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSWifiStrip C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
add_compile_options(-O2 -Wall -Wno-multichar -Wno-pointer-sign)

set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
add_library(WifiStrip SHARED wifi-strip.c ../core/wificore.c ../core/wifimac.c ../core/wifiurl.c ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c)
target_include_directories(WifiStrip PRIVATE ${B} ${TC})
if(TARGET retrocrt)
    add_dependencies(WifiStrip retrocrt)
endif()
set_target_properties(WifiStrip PROPERTIES LINK_FLAGS "-Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/wifi-strip.exp")
target_link_libraries(WifiStrip ControlStripLib AppearanceLib InternetConfigLib)

set(OUT "EncoreOS Wi-Fi Strip")
add_custom_command(OUTPUT WifiStrip.pef
    COMMAND ${MAKE_PEF} libWifiStrip.so -o WifiStrip.pef
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/../tools/pef-set-main.py WifiStrip.pef ControlStripModule
    DEPENDS WifiStrip ${CMAKE_CURRENT_SOURCE_DIR}/../tools/pef-set-main.py)
add_custom_command(OUTPUT WifiStrip.bin
    COMMAND ${REZ} ${CMAKE_CURRENT_SOURCE_DIR}/wifi-strip.r -I${REZ_INCLUDE_PATH}
            -o WifiStrip.bin -t sdev -c EnWS --data WifiStrip.pef
    DEPENDS WifiStrip.pef ${CMAKE_CURRENT_SOURCE_DIR}/wifi-strip.r)
add_custom_target(WifiStripModule ALL DEPENDS WifiStrip.bin)
