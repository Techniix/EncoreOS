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
if(FW_MBEDTLS)
    set(FETCHCONTENT_SOURCE_DIR_MBEDTLS ${FW_MBEDTLS} CACHE PATH "" FORCE)
endif()
FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
    URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b)
FetchContent_MakeAvailable(mbedtls)
# where the rooms are (relay/README.md); empty: this build offers no codes
set(FW_ROOMS_ADDRESS "wss://game-rooms.blumoon94.workers.dev" CACHE STRING "The game rooms' server, e.g. wss://game-rooms.example.workers.dev")
set_source_files_properties(rooms.c PROPERTIES COMPILE_DEFINITIONS "FW_ROOMS_ADDRESS=\"${FW_ROOMS_ADDRESS}\"")

# music and sounds: laid together, and put inside the application
file(GLOB FW_PACKED ${CMAKE_CURRENT_SOURCE_DIR}/music/*.ogg ${CMAKE_CURRENT_SOURCE_DIR}/sounds/*.ogg ${CMAKE_CURRENT_SOURCE_DIR}/art/stage.world)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gracedread.pack
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/pack.py ${CMAKE_CURRENT_BINARY_DIR}/gracedread.pack ${FW_PACKED}
    DEPENDS ${FW_PACKED} ${CMAKE_CURRENT_SOURCE_DIR}/tools/pack.py VERBATIM)
if(COMMAND add_application)      # EncoreOS, with its SDK's toolchain file
add_application(GraceDread main.c sim.c society.c politics.c pantheon.c life.c plan.c names.c world.c render.c panview.c pages.c title.c tray.c art.c sheets.c assets.c net.c present.c hearing.c rooms.c squeeze.c pack.c bank.c music.c sounds.c DATA gracedread.pack CREATOR "EnFm" ICON icon.png DOC_ICON icon-world.png OPENS FwLd SURFACE)
target_compile_options(GraceDread.program PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(GraceDread.program PRIVATE m mbedtls)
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

find_package(Threads REQUIRED)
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
