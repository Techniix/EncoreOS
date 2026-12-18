# EncoreBridgeLib (guest side of the Encore Bridge). With Retro68:
#   cmake -S guest/bridge -B build/bridge -DCMAKE_TOOLCHAIN_FILE=.../retroppc.toolchain.cmake
# eb_methods.c/.h are generated: `encoreos bridge-gen bridge/schema.toml guest/bridge`
cmake_minimum_required(VERSION 3.13)
project(EncoreBridgeLib C)
set(TC vendor/tinycbor)
add_library(EncoreBridge STATIC eb.c eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c)
target_include_directories(EncoreBridge PUBLIC . ${TC})
set_target_properties(EncoreBridge PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
