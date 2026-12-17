# SPDX-License-Identifier: GPL-2.0-or-later
#
# research/ppc-fpu/fpbench.c as a Mac OS 9 application, timed with
# Microseconds() and linked against Apple's MathLib. Under the oracle VM it
# writes Results:fpbench.out. G3 code generation (-mcpu=750), which is what
# most Mac OS 9 software shipped with (and keeps the compiler from
# auto-vectorizing to AltiVec).
cmake_minimum_required(VERSION 3.13)
project(EncoreOSFPBench C CXX)

add_application(EncoreOSFPBench ../../research/ppc-fpu/fpbench.c CONSOLE)
target_compile_definitions(EncoreOSFPBench PRIVATE ENCOREOS_MAC)
target_compile_options(EncoreOSFPBench PRIVATE -O2 -mcpu=750)
target_link_libraries(EncoreOSFPBench MathLib)
