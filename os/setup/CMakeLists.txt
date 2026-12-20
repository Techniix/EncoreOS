# EncoreOS Setup (docs/design/installer.md): the installer shown before
# Mac OS starts, drawn with the Media Creator's Platinum renderer.
#   cmake -S os/setup -B build/setup && cmake --build build/setup
cmake_minimum_required(VERSION 3.16)
project(EncoreOSSetup C)
set(CMAKE_C_STANDARD 99)
set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../../guest/firmware)
set(PT ${CMAKE_CURRENT_SOURCE_DIR}/../mediacreator/platinum)
find_package(SDL2 REQUIRED)
add_executable(encoreos-setup setup.c ${PT}/platinum.c ${FW}/font_sys.c)
target_include_directories(encoreos-setup PRIVATE ${PT})
target_link_libraries(encoreos-setup PRIVATE SDL2::SDL2)
target_compile_options(encoreos-setup PRIVATE -Wall -Wextra)
install(TARGETS encoreos-setup DESTINATION bin)
