# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS Media Creator for Mac OS 9 (Retro68):
#   cmake -S os/mediacreator/macos9 -B build/mc9 \
#     -DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
cmake_minimum_required(VERSION 3.13)
project(EncoreOSMediaCreator9 C)
set(CORE ${CMAKE_CURRENT_SOURCE_DIR}/../core)
add_application(EncoreOSMediaCreator mediacreator9.c ${CORE}/disc.c ${CORE}/panes.c
    ${CORE}/media.c ${CORE}/sha256.c ${CORE}/blockio.c size.r CREATOR "EnMC")
target_link_libraries(EncoreOSMediaCreator AppearanceLib ControlsLib)
set_target_properties(EncoreOSMediaCreator PROPERTIES COMPILE_OPTIONS "-std=gnu99")
