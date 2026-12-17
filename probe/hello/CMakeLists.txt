# SPDX-License-Identifier: GPL-2.0-or-later
#
# Build with a Retro68 toolchain file, for example:
#   cmake -S probe/hello -B build/hello-ppc \
#     -DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
# or retrocarbon.toolchain.cmake for a Carbon build.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSHello C CXX)

add_application(EncoreOSHello hello.c CONSOLE)
