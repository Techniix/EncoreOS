# SPDX-License-Identifier: GPL-2.0-or-later
#
# The keyboard probe: records what typing produces in Mac OS while the
# oracle harness types over QMP (encoreos oracle run --type).
#   cmake -S probe/keys -B build/probe-keys \
#     -DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
cmake_minimum_required(VERSION 3.13)
project(EncoreOSProbeKeys C)
add_application(probe_keys keys.c ../runtime/probe_rt.c)
target_include_directories(probe_keys PRIVATE ../runtime)
set_target_properties(probe_keys PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
