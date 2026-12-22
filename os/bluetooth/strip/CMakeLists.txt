# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS Bluetooth Control Strip module. Build with the Retro68
# PowerPC toolchain (retroppc). The result, "EncoreOS Bluetooth", goes in
# the Control Strip Modules folder.
#
# How a module is packaged: a PowerPC code fragment exporting
# ControlStripModule, with the PEF in the data fork, a 'cfrg' resource
# pointing at it, Finder type 'sdev'. The fragment's main must be the
# export (tools/pef-set-main.py), and the file needs its bundle bit for
# the strip to let a copy be dragged out.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSBluetoothStrip C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
add_compile_options(-O2 -Wall -Wno-multichar -Wno-pointer-sign)

set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
add_library(BluetoothStrip SHARED bluetooth-strip.c ../../wifi/core/wificore.c ../../wifi/core/wifimac.c ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c)
target_include_directories(BluetoothStrip PRIVATE ${B} ${TC})
if(TARGET retrocrt)
    add_dependencies(BluetoothStrip retrocrt)
endif()
set_target_properties(BluetoothStrip PROPERTIES LINK_FLAGS "-Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/bluetooth-strip.exp")
target_link_libraries(BluetoothStrip ControlStripLib AppearanceLib)

set(OUT "EncoreOS Bluetooth")
add_custom_command(OUTPUT BluetoothStrip.pef
    COMMAND ${MAKE_PEF} libBluetoothStrip.so -o BluetoothStrip.pef
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/../../wifi/tools/pef-set-main.py BluetoothStrip.pef ControlStripModule
    DEPENDS BluetoothStrip ${CMAKE_CURRENT_SOURCE_DIR}/../../wifi/tools/pef-set-main.py)
add_custom_command(OUTPUT BluetoothStrip.bin
    COMMAND ${REZ} ${CMAKE_CURRENT_SOURCE_DIR}/bluetooth-strip.r -I${REZ_INCLUDE_PATH}
            -o BluetoothStrip.bin -t sdev -c EnBS --data BluetoothStrip.pef
    DEPENDS BluetoothStrip.pef ${CMAKE_CURRENT_SOURCE_DIR}/bluetooth-strip.r)
add_custom_target(BluetoothStripModule ALL DEPENDS BluetoothStrip.bin)
