# SPDX-License-Identifier: MIT
# The EncoreOS app host (PowerPC, Retro68): built once, then copied into
# every native application by the SDK's packer (docs/design/native-apps.md).
cmake_minimum_required(VERSION 3.13)
project(EncoreAppHost C)
set(HC ${CMAKE_CURRENT_SOURCE_DIR}/../../guest/hypercall)
add_application(EncoreAppHost apphost.c pseudo.c size.r ../generated/dispatch.c ${HC}/encore_hcall.c
    TYPE "APPL" CREATOR "EnNA")
target_include_directories(EncoreAppHost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${HC})
set_target_properties(EncoreAppHost PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_compile_options(EncoreAppHost PRIVATE -Wall -Wno-multichar -Wno-pointer-sign -Os)
target_link_libraries(EncoreAppHost AppearanceLib ControlsLib WindowsLib MenusLib DialogsLib FontManager NameRegistryLib)
