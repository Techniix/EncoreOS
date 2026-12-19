# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS hypercall test program (Retro68 retroppc, multiversal interfaces)
cmake_minimum_required(VERSION 3.13)
project(EncoreOSHCTest C CXX)
add_application(EncoreOSHCTest hctest.c ../encore_hcall.c CONSOLE)
target_include_directories(EncoreOSHCTest PRIVATE ..)
set_target_properties(EncoreOSHCTest PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_link_libraries(EncoreOSHCTest NameRegistryLib)
