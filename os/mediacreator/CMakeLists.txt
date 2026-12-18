# EncoreOS Media Creator (docs/design/media-creator.md)
#
#   Windows, Mac OS X, Linux: SDL2 front end with the Platinum renderer
#     cmake -S os/mediacreator -B build/mc && cmake --build build/mc
#   Mac OS 9: the Retro68 front end (os/mediacreator/macos9), later
cmake_minimum_required(VERSION 3.16)
project(EncoreOSMediaCreator C)
set(CMAKE_C_STANDARD 99)

set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../../guest/firmware)
add_library(mccore STATIC core/disc.c core/panes.c)
target_include_directories(mccore PUBLIC core)

find_package(SDL2 REQUIRED)
add_executable(encoreos-media-creator WIN32
    sdl/main.c platinum/platinum.c ${FW}/font_sys.c)
target_include_directories(encoreos-media-creator PRIVATE platinum)
target_link_libraries(encoreos-media-creator PRIVATE mccore SDL2::SDL2main SDL2::SDL2)
if(NOT WIN32)
    target_compile_definitions(encoreos-media-creator PRIVATE _DEFAULT_SOURCE _FILE_OFFSET_BITS=64)
    target_compile_definitions(mccore PRIVATE _FILE_OFFSET_BITS=64)
endif()
if(APPLE)
    set_target_properties(encoreos-media-creator PROPERTIES MACOSX_BUNDLE TRUE
        OUTPUT_NAME "EncoreOS Media Creator")
endif()

add_executable(disccheck tests/disccheck.c)
target_link_libraries(disccheck PRIVATE mccore)
if(NOT WIN32)
    target_compile_definitions(disccheck PRIVATE _DEFAULT_SOURCE _FILE_OFFSET_BITS=64)
endif()
