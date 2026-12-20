# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS's own Mac OS 9 applications that show the real PC: About
# EncoreOS and PC Monitor (owner request 2026-12-19). Retro68 PowerPC.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSSysApps C)
set(B ${CMAKE_CURRENT_SOURCE_DIR}/../../guest/bridge)
set(TC ${B}/vendor/tinycbor)
set(W ${CMAKE_CURRENT_SOURCE_DIR}/../wifi/core)
set(COMMON sysapp.c ${W}/wificore.c ${W}/wifimac.c ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c)
add_application(AboutEncoreOS about.c ${COMMON} TYPE "APPL" CREATOR "EnAb")
add_application(PCMonitor monitor.c ${COMMON} TYPE "APPL" CREATOR "EnPM")
add_application(NetworkShares shares.c ${COMMON} TYPE "APPL" CREATOR "EnNS")
add_application(SoftwareLibrary library.c ${COMMON} TYPE "APPL" CREATOR "EnSL")
add_application(EncoreOSUpdate update.c ${COMMON} TYPE "APPL" CREATOR "EnUp")
add_application(WebBrowser web.c ${COMMON} TYPE "APPL" CREATOR "EnWB")
add_application(StartupSystem startup.c ${COMMON} TYPE "APPL" CREATOR "EnSS")
target_link_libraries(StartupSystem IconServicesLib)
foreach(t AboutEncoreOS PCMonitor NetworkShares SoftwareLibrary EncoreOSUpdate WebBrowser StartupSystem)
    target_include_directories(${t} PRIVATE ${B} ${TC})
    set_target_properties(${t} PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
    target_compile_options(${t} PRIVATE -Wall -Wno-multichar -Wno-pointer-sign)
    target_link_libraries(${t} AppearanceLib ControlsLib)
endforeach()
