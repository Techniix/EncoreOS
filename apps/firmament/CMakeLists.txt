# Firmament: a god game for EncoreOS (docs/design/firmament.md)
cmake_minimum_required(VERSION 3.13)
project(Firmament C)
add_application(Firmament main.c sim.c render.c CREATOR "EnFm" ICON icon.png OPENS FwLd)
target_compile_options(Firmament.program PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)

# the rules' own test: deterministic whatever the number of threads
add_executable(firmament-simtest tests/simtest.c sim.c)
find_package(Threads REQUIRED)
target_link_libraries(firmament-simtest PRIVATE Threads::Threads)
