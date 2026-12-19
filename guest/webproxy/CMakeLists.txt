# SPDX-License-Identifier: GPL-2.0-or-later
# EncoreOS Web Proxy: background-only PowerPC (CFM) application for the
# Extensions folder that points Internet Config's HTTP/FTP proxies at
# EncoreOS's web gateway (see webproxy.c). Builds with Retro68's
# multiversal interfaces (retroppc toolchain).
cmake_minimum_required(VERSION 3.13)
project(EncoreOSWebProxy C)
set(CMAKE_C_STANDARD 99)
add_compile_options(-O2 -Wall -Wno-multichar -ffunction-sections)
add_application(EncoreOSWebProxy
    TYPE appe CREATOR EnWP
    FILES webproxy.c webproxy.r)
target_link_libraries(EncoreOSWebProxy InternetConfigLib NameRegistryLib)
set_target_properties(EncoreOSWebProxy PROPERTIES LINK_FLAGS "-Wl,-gc-sections")
