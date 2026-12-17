# SPDX-License-Identifier: GPL-2.0-or-later
#
# EncoreOS Launcher: runs test apps from a hot-plugged "Results" volume, so
# oracle runs can restore a booted snapshot instead of booting each time.
cmake_minimum_required(VERSION 3.13)
project(EncoreOSLauncher C CXX)

add_application(EncoreOSLauncher launcher.c launcher.r)
