# Grace & Dread: a god game for EncoreOS (docs/design/grace-and-dread.md)
cmake_minimum_required(VERSION 3.13)
project(GraceDread C)
# TLS for the way to the game rooms (rooms.c). -DFW_MBEDTLS=DIR: sources already here
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
if(FW_MBEDTLS)
    set(FETCHCONTENT_SOURCE_DIR_MBEDTLS ${FW_MBEDTLS} CACHE PATH "" FORCE)
endif()
FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
    URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b)
FetchContent_MakeAvailable(mbedtls)
# where the rooms are (relay/README.md); empty: this build offers no codes
option(FW_DESKTOP "the game itself for this system, on SDL3, and not only its tests" OFF)
set(FW_ROOMS_ADDRESS "wss://game-rooms.blumoon94.workers.dev" CACHE STRING "The game rooms' server, e.g. wss://game-rooms.example.workers.dev")
set_source_files_properties(rooms.c PROPERTIES COMPILE_DEFINITIONS "FW_ROOMS_ADDRESS=\"${FW_ROOMS_ADDRESS}\"")

if(WIN32)
    # the same layout of structures as everywhere else, and nothing to install beside the program
    add_compile_options(-mno-ms-bitfields)
    add_link_options(-static)
    link_libraries(ws2_32 crypt32 bcrypt)
endif()

find_package(Threads REQUIRED)

# music and sounds: laid together, and put inside the application
file(GLOB FW_PACKED ${CMAKE_CURRENT_SOURCE_DIR}/music/*.ogg ${CMAKE_CURRENT_SOURCE_DIR}/sounds/*.ogg ${CMAKE_CURRENT_SOURCE_DIR}/art/stage.world)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gracedread.pack
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/pack.py ${CMAKE_CURRENT_BINARY_DIR}/gracedread.pack ${FW_PACKED}
    DEPENDS ${FW_PACKED} ${CMAKE_CURRENT_SOURCE_DIR}/tools/pack.py VERBATIM)
set(FW_GAME main.c sim.c society.c politics.c pantheon.c life.c plan.c names.c world.c render.c panview.c pages.c title.c tray.c art.c sheets.c assets.c net.c hearing.c rooms.c squeeze.c pack.c bank.c music.c sounds.c)
if(COMMAND add_application)      # EncoreOS, with its SDK's toolchain file
    add_application(GraceDread ${FW_GAME} present.c DATA gracedread.pack CREATOR "EnFm" ICON icon.png DOC_ICON icon-world.png OPENS FwLd SURFACE)
    target_compile_options(GraceDread.program PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(GraceDread.program PRIVATE m mbedtls)
elseif(FW_DESKTOP)               # Windows, macOS, Linux: desk/
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
    set(SDL_GPU OFF CACHE BOOL "" FORCE)
    if(FW_SDL3)
        set(FETCHCONTENT_SOURCE_DIR_SDL3 ${FW_SDL3} CACHE PATH "" FORCE)
    endif()
    FetchContent_Declare(SDL3
        URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
        URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)
    FetchContent_MakeAvailable(SDL3)
    execute_process(COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/desk/icons.py ${CMAKE_CURRENT_SOURCE_DIR}/icon.png ${CMAKE_CURRENT_BINARY_DIR}
        COMMAND_ERROR_IS_FATAL ANY)
    set(FW_DRESS)
    if(WIN32)
        enable_language(RC)
        set(FW_DRESS desk/gracedread.rc)
        set_source_files_properties(desk/gracedread.rc PROPERTIES COMPILE_OPTIONS "-I${CMAKE_CURRENT_BINARY_DIR};-I${CMAKE_CURRENT_SOURCE_DIR}/desk")
    elseif(APPLE)
        set(FW_DRESS ${CMAKE_CURRENT_BINARY_DIR}/gracedread.icns)
        set_source_files_properties(${FW_DRESS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    endif()
    add_executable(GraceDread WIN32 MACOSX_BUNDLE ${FW_GAME} desk/desk.c desk/winlink.c ${FW_DRESS} ${CMAKE_CURRENT_BINARY_DIR}/gracedread.pack)
    set_target_properties(GraceDread PROPERTIES MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/desk/Info.plist.in)
    target_include_directories(GraceDread PRIVATE . ../../sdk/include)
    target_compile_options(GraceDread PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
    set_source_files_properties(main.c sounds.c desk/desk.c PROPERTIES
        COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/desk/desk.h;-fpascal-strings;-Wno-multichar;-Wno-pointer-sign")
    set_source_files_properties(main.c PROPERTIES COMPILE_DEFINITIONS main=fw_main)
    target_link_libraries(GraceDread PRIVATE SDL3::SDL3-static mbedtls Threads::Threads)
    if(NOT WIN32)
        target_link_libraries(GraceDread PRIVATE m)
    endif()
    add_custom_command(TARGET GraceDread POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/gracedread.pack $<TARGET_FILE_DIR:GraceDread>/$<$<BOOL:${APPLE}>:../Resources/>gracedread.pack)
endif()

# the high-definition art (art/*.png, art/sheets.txt) is built into the
# program by assets.c; it is rebuilt when the art changes
set(FW_ART_FILES ${CMAKE_CURRENT_SOURCE_DIR}/art/sheets.txt ${CMAKE_CURRENT_SOURCE_DIR}/art/buildings.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/nature.png ${CMAKE_CURRENT_SOURCE_DIR}/art/people.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/creatures.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/pantheon.png ${CMAKE_CURRENT_SOURCE_DIR}/art/font.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/living.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/towns.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/scenery.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/plants.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/beasts.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/mountains.png
    ${CMAKE_CURRENT_SOURCE_DIR}/art/title.png)
set_source_files_properties(assets.c PROPERTIES OBJECT_DEPENDS "${FW_ART_FILES}"
    COMPILE_DEFINITIONS "FW_ART_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/art\"")

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
# the rules' own test: deterministic whatever the number of threads, and
# after a save and load; faith, prayers, plagues and resting powers happen
add_executable(gracedread-simtest tests/simtest.c sim.c society.c politics.c pantheon.c life.c plan.c names.c world.c)
target_link_libraries(gracedread-simtest PRIVATE Threads::Threads)
# a network game: a host and a late joiner over loopback stay identical
add_executable(gracedread-nettest tests/nettest.c net.c rooms.c squeeze.c sim.c society.c politics.c pantheon.c life.c plan.c names.c world.c)
target_link_libraries(gracedread-nettest PRIVATE Threads::Threads mbedtls)
# a match between two computers, whatever their systems
add_executable(gracedread-crosstest tests/crosstest.c net.c rooms.c squeeze.c sim.c society.c politics.c pantheon.c life.c plan.c names.c world.c)
target_link_libraries(gracedread-crosstest PRIVATE Threads::Threads mbedtls)
# the art, drawn to image files to look at without EncoreOS
add_executable(gracedread-rendertest tests/rendertest.c render.c panview.c pages.c tray.c art.c sheets.c assets.c sim.c society.c politics.c pantheon.c life.c plan.c names.c world.c)
target_link_libraries(gracedread-rendertest PRIVATE Threads::Threads m)
# whole matches between gods the computer plays: that they end, stay in
# step, and give every god a chance
add_executable(gracedread-matchtest tests/matchtest.c sim.c society.c politics.c pantheon.c life.c plan.c names.c world.c)
target_link_libraries(gracedread-matchtest PRIVATE Threads::Threads)
# the state of a match in numbers: every build must print the same
add_executable(gracedread-steptest tests/steptest.c sim.c society.c politics.c pantheon.c life.c plan.c names.c world.c)
target_link_libraries(gracedread-steptest PRIVATE Threads::Threads)
# and the numbers that belong to this version of the rules, so that a changed rule raises FW_RULES
add_executable(gracedread-rulestest tests/rulestest.c sim.c society.c politics.c pantheon.c life.c plan.c names.c world.c)
target_link_libraries(gracedread-rulestest PRIVATE Threads::Threads)
# the music: every piece unpacks whole, none silent or clipped, and the effects with it
add_executable(gracedread-musictest tests/musictest.c pack.c music.c bank.c)
target_link_libraries(gracedread-musictest PRIVATE m)
