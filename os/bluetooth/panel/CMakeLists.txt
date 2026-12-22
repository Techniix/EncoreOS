# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS Bluetooth control panel (application-style, type 'APPC', like the
# EncoreOS panel). Build with the Retro68 PowerPC toolchain (retroppc).
cmake_minimum_required(VERSION 3.13)
project(EncoreOSBluetoothPanel C)
set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
add_application(BluetoothPanel bluetooth-panel.c ../../wifi/core/wificore.c ../../wifi/core/wifimac.c ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c
    TYPE "APPC" CREATOR "EnBH")
target_include_directories(BluetoothPanel PRIVATE ${B} ${TC})
set_target_properties(BluetoothPanel PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_compile_options(BluetoothPanel PRIVATE -Wall -Wno-multichar -Wno-pointer-sign)
target_link_libraries(BluetoothPanel AppearanceLib ControlsLib)
