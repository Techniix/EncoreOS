# SPDX-License-Identifier: GPL-2.0-or-later
# Install EncoreOS (Mac OS 9 style installer). Build with a Retro68
# toolchain file, e.g.
#   cmake -S os/installer -B build/installer \
#     -DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
cmake_minimum_required(VERSION 3.13)
project(InstallEncoreOS C)
add_application(InstallEncoreOS installer.c CREATOR "EnIn")
target_link_libraries(InstallEncoreOS AppearanceLib ControlsLib)
