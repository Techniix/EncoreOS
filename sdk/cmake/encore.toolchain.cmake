# SPDX-License-Identifier: MIT
# EncoreOS native SDK: CMake toolchain file (docs/native-sdk.md).
#
#   cmake -B build -DCMAKE_TOOLCHAIN_FILE=<sdk>/cmake/encore.toolchain.cmake
#
# Native applications are x86-64 Linux programs that call the Mac OS 9
# Toolbox through EncoreOS's app host. This file picks Clang (for "\p"
# Pascal string literals, as classic Mac compilers had them) and defines
#
#   add_application(Name source... [RESOURCES file.r...] [CREATOR "xxxx"]
#                   [TYPE "APPL"] [ICON icon.png] [OPENS TEXT ...])
#
# which builds the program, compiles the resources with Retro68's Rez and
# packs both with the app host into Name.bin (MacBinary). ICON makes the
# Finder icon (all classic sizes and depths) and the Finder bundle from a
# square PNG (needs Python's Pillow).
#
# Settings (cache variables or environment):
#   ENCORE_APPHOST   the app host, MacBinary (built from sdk/apphost with
#                    Retro68; the SDK release ships it)
#   ENCORE_REZ       Retro68's Rez, when an application has resources
#   ENCORE_RINCLUDES directory of Rez includes (Types.r...), Retro68's
#                    RIncludes

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(ENCORE_SDK "${CMAKE_CURRENT_LIST_DIR}/.." CACHE PATH "EncoreOS SDK")
get_filename_component(ENCORE_SDK "${ENCORE_SDK}" ABSOLUTE)

if(NOT CMAKE_C_COMPILER)
    find_program(ENCORE_CLANG clang)
    if(ENCORE_CLANG)
        set(CMAKE_C_COMPILER "${ENCORE_CLANG}")
    endif()
endif()
if(NOT CMAKE_CXX_COMPILER)
    find_program(ENCORE_CLANGXX clang++)
    if(ENCORE_CLANGXX)
        set(CMAKE_CXX_COMPILER "${ENCORE_CLANGXX}")
    endif()
endif()
set(CMAKE_C_FLAGS_INIT "-fpascal-strings -Wall")
set(CMAKE_CXX_FLAGS_INIT "-fpascal-strings -Wall")

if(NOT ENCORE_APPHOST AND DEFINED ENV{ENCORE_APPHOST})
    set(ENCORE_APPHOST "$ENV{ENCORE_APPHOST}")
endif()
if(NOT ENCORE_APPHOST AND EXISTS "${ENCORE_SDK}/prebuilt/EncoreAppHost.bin")
    set(ENCORE_APPHOST "${ENCORE_SDK}/prebuilt/EncoreAppHost.bin")
endif()
set(ENCORE_APPHOST "${ENCORE_APPHOST}" CACHE FILEPATH "EncoreOS app host (MacBinary)")
if(NOT ENCORE_REZ AND DEFINED ENV{ENCORE_REZ})
    set(ENCORE_REZ "$ENV{ENCORE_REZ}")
endif()
set(ENCORE_REZ "${ENCORE_REZ}" CACHE FILEPATH "Retro68's Rez")
if(NOT ENCORE_RINCLUDES AND DEFINED ENV{ENCORE_RINCLUDES})
    set(ENCORE_RINCLUDES "$ENV{ENCORE_RINCLUDES}")
endif()
set(ENCORE_RINCLUDES "${ENCORE_RINCLUDES}" CACHE PATH "Rez includes")

function(encore_library)
    if(TARGET encore)
        return()
    endif()
    # libencore is C: a C++ application's project lists both languages
    get_property(langs GLOBAL PROPERTY ENABLED_LANGUAGES)
    if(NOT "C" IN_LIST langs)
        message(FATAL_ERROR "EncoreOS SDK: declare the project with C as well, e.g. project(Name C CXX); the SDK's library is C")
    endif()
    add_library(encore STATIC
        "${ENCORE_SDK}/libencore/encore.c"
        "${ENCORE_SDK}/libencore/pseudo.c"
        "${ENCORE_SDK}/generated/toolbox_calls.c")
    target_include_directories(encore PUBLIC "${ENCORE_SDK}/include"
        PRIVATE "${ENCORE_SDK}/libencore")
    # one section per function: programs link only the calls they make
    target_compile_options(encore PRIVATE -O2 -fPIC -ffunction-sections -fdata-sections)
    find_package(Threads REQUIRED)
    target_link_libraries(encore PUBLIC Threads::Threads)
endfunction()

function(add_application name)
    cmake_parse_arguments(A "" "CREATOR;TYPE;ICON" "RESOURCES;OPENS" ${ARGN})
    if(NOT A_CREATOR)
        set(A_CREATOR "????")
    endif()
    if(NOT A_TYPE)
        set(A_TYPE "APPL")
    endif()
    if(NOT ENCORE_APPHOST OR NOT EXISTS "${ENCORE_APPHOST}")
        message(FATAL_ERROR "add_application: set ENCORE_APPHOST to the SDK's EncoreAppHost.bin")
    endif()
    encore_library()
    add_executable(${name}.program ${A_UNPARSED_ARGUMENTS})
    set_target_properties(${name}.program PROPERTIES OUTPUT_NAME "${name}.program")
    target_link_libraries(${name}.program PRIVATE encore)
    target_link_options(${name}.program PRIVATE -Wl,--gc-sections)

    set(res_args "")
    set(res_deps "")
    if(A_RESOURCES)
        if(NOT ENCORE_REZ)
            message(FATAL_ERROR "add_application: ${name} has resources; set ENCORE_REZ to Retro68's Rez")
        endif()
        # Rez writes MacBinary for a .bin name (for others, a Basilisk II
        # style .rsrc folder); the packer takes the resource fork out
        set(rsrc "${CMAKE_CURRENT_BINARY_DIR}/${name}.rsrc.bin")
        set(srcs "")
        foreach(r ${A_RESOURCES})
            get_filename_component(r "${r}" ABSOLUTE)
            list(APPEND srcs "${r}")
        endforeach()
        set(inc "")
        if(ENCORE_RINCLUDES)
            set(inc -I "${ENCORE_RINCLUDES}")
        endif()
        add_custom_command(OUTPUT "${rsrc}"
            COMMAND "${ENCORE_REZ}" ${inc} ${srcs} -o "${rsrc}"
            DEPENDS ${srcs} VERBATIM)
        set(res_args --resources "${rsrc}")
        set(res_deps "${rsrc}")
    endif()
    if(A_ICON)
        get_filename_component(A_ICON "${A_ICON}" ABSOLUTE)
        list(APPEND res_args --icon "${A_ICON}")
        list(APPEND res_deps "${A_ICON}")
    endif()
    foreach(t ${A_OPENS})
        list(APPEND res_args --opens "${t}")
    endforeach()
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${name}.bin"
        COMMAND ${CMAKE_COMMAND} -E env "PYTHONPATH=${ENCORE_SDK}/../tools"
                python3 -m encoreos.nativepack --host "${ENCORE_APPHOST}"
                --program "$<TARGET_FILE:${name}.program>" ${res_args}
                --name "${name}" --creator "${A_CREATOR}" --type "${A_TYPE}"
                -o "${CMAKE_CURRENT_BINARY_DIR}/${name}.bin"
        DEPENDS ${name}.program ${res_deps} "${ENCORE_APPHOST}" VERBATIM)
    add_custom_target(${name} ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${name}.bin")
endfunction()
