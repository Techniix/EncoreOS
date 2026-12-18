# SPDX-License-Identifier: GPL-2.0-or-later
# The EncoreOS control panel (an application-style control panel, file
# type 'APPC', like Mac OS 9's Appearance). Build with a Retro68 toolchain.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSPanel C)
add_application(EncoreOSPanel encoreos-cp.c TYPE "APPC" CREATOR "EnCP")
target_link_libraries(EncoreOSPanel AppearanceLib ControlsLib)
