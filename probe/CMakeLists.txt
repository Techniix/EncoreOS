# SPDX-License-Identifier: GPL-2.0-or-later
#
# Builds one probe application per generated suite.
#
#   encoreos probe gen probe/suites/*.yaml -o build/probe-src
#   cmake -S probe -B build/probe -DPROBE_GEN_DIR=$PWD/build/probe-src \
#     -DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
#   cmake --build build/probe
cmake_minimum_required(VERSION 3.13)
project(EncoreOSProbes C CXX)

if(NOT PROBE_GEN_DIR)
  message(FATAL_ERROR "Set PROBE_GEN_DIR to the output of 'encoreos probe gen'")
endif()

file(GLOB SUITE_SOURCES "${PROBE_GEN_DIR}/probe_*.c")
foreach(src ${SUITE_SOURCES})
  get_filename_component(stem ${src} NAME_WE)
  add_application(${stem} ${src} ${CMAKE_CURRENT_SOURCE_DIR}/runtime/probe_rt.c CONSOLE)
  target_include_directories(${stem} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/runtime)
  if(stem STREQUAL "probe_mathlib")
    # Apple's MathLib from the System Folder, not a static libm
    target_link_libraries(${stem} MathLib)
  elseif(stem STREQUAL "probe_appearance")
    # the theme drawing routines live in AppearanceLib
    target_link_libraries(${stem} AppearanceLib)
  endif()
endforeach()
