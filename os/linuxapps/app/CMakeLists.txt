# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS Linux Windows: Linux apps' windows as Mac OS 9 windows (stage 1
# of docs/design/seamless-linux-apps.md). Build with the Retro68 PowerPC
# toolchain (retroppc).
cmake_minimum_required(VERSION 3.13)
project(EncoreOSLinuxWindows C)
set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
set(W ${CMAKE_CURRENT_SOURCE_DIR}/../../wifi/core)
# The Finder icon of each Linux app (os/linuxapps/stub): its code goes
# into Linux Windows as a resource ('STUB' 128), and Linux Windows writes
# a copy for every installed app into "Applications (Linux)".
add_application(LinuxAppStub ../stub/linux-app-stub.c TYPE "APPL" CREATOR "EnLA")
set_target_properties(LinuxAppStub PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/stub.r
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/../tools/bin2rez.py
            ${CMAKE_CURRENT_BINARY_DIR}/LinuxAppStub.pef ${CMAKE_CURRENT_BINARY_DIR}/stub.r STUB 128
    DEPENDS LinuxAppStub ${CMAKE_CURRENT_SOURCE_DIR}/../tools/bin2rez.py)
add_application(LinuxWindows linux-windows.c linux-windows.r ${CMAKE_CURRENT_BINARY_DIR}/stub.r getapps.c appset.c appmenus.c ../core/lacore.c ${W}/wificore.c ${W}/wifimac.c ${W}/wifiurl.c
    ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c
    TYPE "APPL" CREATOR "EnLW")
target_include_directories(LinuxWindows PRIVATE ${B} ${TC})
set_target_properties(LinuxWindows PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_compile_options(LinuxWindows PRIVATE -Wall -Wno-multichar -Wno-pointer-sign)
target_link_libraries(LinuxWindows MenusLib AppearanceLib ControlsLib DragLib InternetConfigLib NavigationLib)
add_dependencies(LinuxWindows LinuxAppStub)
