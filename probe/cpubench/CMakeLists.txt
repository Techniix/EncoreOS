# SPDX-License-Identifier: GPL-2.0-or-later
#
# research/ppc-cpu/cpubench.c as a Mac OS 9 application: call, return,
# cross-fragment and jump-table costs, timed with Microseconds(). Under the
# oracle VM it writes Results:cpubench.out.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSCPUBench C CXX)

add_application(EncoreOSCPUBench ../../research/ppc-cpu/cpubench.c CONSOLE)
# -fno-builtin: fabs and copysign must really call MathLib (another fragment)
target_compile_options(EncoreOSCPUBench PRIVATE -O2 -mcpu=750 -fno-builtin)
target_link_libraries(EncoreOSCPUBench MathLib)
