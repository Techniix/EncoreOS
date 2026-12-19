# EncoreOS Media Creator (docs/design/media-creator.md)
#
#   Windows, Mac OS X, Linux: SDL2 front end with the Platinum renderer
#     cmake -S os/mediacreator -B build/mc && cmake --build build/mc
#   Mac OS 9: the Retro68 front end (os/mediacreator/macos9), later
cmake_minimum_required(VERSION 3.16)
project(EncoreOSMediaCreator C CXX)
set(CMAKE_C_STANDARD 99)

set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../../guest/firmware)
add_library(mccore STATIC core/disc.c core/panes.c core/media.c core/sha256.c core/stdio_io.c core/blockio.c)
target_include_directories(mccore PUBLIC core)

find_package(SDL2 REQUIRED)
# USB sticks: our sysfs code on Linux; Raspberry Pi Imager's drive
# enumeration (vendor/drivelist, Apache-2.0) on Windows and macOS
set(CMAKE_CXX_STANDARD 17)
# CD drives (sdl/cdrom.h): sysfs and /dev/srN on Linux, drive letters on
# Windows, IOKit and authopen on macOS
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(USB_SRC sdl/usb_linux.c sdl/cdrom_linux.c)
elseif(WIN32)
    set(USB_SRC sdl/usb_drivelist.cpp vendor/drivelist/drivelist_windows.cpp sdl/mediacreator.rc
        sdl/cdrom_win.c)
elseif(APPLE)
    enable_language(OBJCXX)
    set(USB_SRC sdl/usb_drivelist.cpp vendor/drivelist/drivelist_darwin.mm sdl/cdrom_mac.cpp)
else()
    set(USB_SRC sdl/usb_none.c sdl/cdrom_none.c)
endif()
add_executable(encoreos-media-creator WIN32
    sdl/main.c sdl/chooser.c sdl/fs.c ${USB_SRC} platinum/platinum.c ${FW}/font_sys.c)
target_include_directories(encoreos-media-creator PRIVATE platinum)
target_link_libraries(encoreos-media-creator PRIVATE mccore SDL2::SDL2main SDL2::SDL2)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # udisks2 OpenDevice over sd-bus: write sticks without running as root
    find_package(PkgConfig)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(SDBUS IMPORTED_TARGET libsystemd)
    endif()
    if(SDBUS_FOUND)
        target_compile_definitions(encoreos-media-creator PRIVATE HAVE_SDBUS)
        target_link_libraries(encoreos-media-creator PRIVATE PkgConfig::SDBUS)
    endif()
endif()
if(WIN32)
    target_link_libraries(encoreos-media-creator PRIVATE setupapi cfgmgr32 ole32 shell32 uuid)
elseif(APPLE)
    target_link_libraries(encoreos-media-creator PRIVATE "-framework Foundation" "-framework Cocoa"
        "-framework DiskArbitration" "-framework IOKit" "-framework Security")
endif()
if(NOT WIN32)
    target_compile_definitions(encoreos-media-creator PRIVATE _DEFAULT_SOURCE _FILE_OFFSET_BITS=64)
    target_compile_definitions(mccore PRIVATE _FILE_OFFSET_BITS=64)
endif()
if(APPLE)
    set_target_properties(encoreos-media-creator PROPERTIES MACOSX_BUNDLE TRUE
        OUTPUT_NAME "EncoreOS Media Creator")
endif()

foreach(t disccheck mkmedia blockio_test)
    add_executable(${t} tests/${t}.c)
    target_link_libraries(${t} PRIVATE mccore)
    if(NOT WIN32)
        target_compile_definitions(${t} PRIVATE _DEFAULT_SOURCE _FILE_OFFSET_BITS=64)
    endif()
endforeach()
