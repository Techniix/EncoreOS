cmake_minimum_required(VERSION 3.13)
project(BridgeTest C)
set(B ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(TC ${B}/vendor/tinycbor)
foreach(app BridgeTest BridgeBench)
string(TOLOWER ${app} src)
add_application(${app} ${src}.c ${B}/eb.c ${B}/eb_methods.c
    ${TC}/cborencoder.c ${TC}/cborencoder_close_container_checked.c
    ${TC}/cborparser.c ${TC}/cborparser_dup_string.c ${TC}/cborerrorstrings.c CREATOR "EnBT")
target_include_directories(${app} PRIVATE ${B} ${TC})
set_target_properties(${app} PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
endforeach()
