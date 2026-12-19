# SPDX-License-Identifier: MIT
# EncoreOS Display: a background-only PowerPC (CFM) application for the
# Extensions folder that sets Mac OS's screen to the session's size on the
# emulated ATI Radeon. Adapted from ClassicMac Display (MIT, see LICENSE).
# Build with Retro68's retroppc toolchain.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSDisplay C)
set(CMAKE_C_STANDARD 99)
add_compile_options(-O2 -Wall -Wno-multichar -ffunction-sections)
add_application(EncoreOSDisplay
    TYPE appe CREATOR EnDs
    FILES display.c display.r)
target_link_libraries(EncoreOSDisplay DisplayLib NameRegistryLib)
set_target_properties(EncoreOSDisplay PROPERTIES LINK_FLAGS "-Wl,-gc-sections")
