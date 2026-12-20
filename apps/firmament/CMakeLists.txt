# Firmament: a god game for EncoreOS (docs/design/firmament.md)
cmake_minimum_required(VERSION 3.13)
project(Firmament C)
add_application(Firmament main.c sim.c society.c politics.c names.c world.c render.c art.c net.c present.c CREATOR "EnFm" ICON icon.png OPENS FwLd SURFACE)
target_compile_options(Firmament.program PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(Firmament.program PRIVATE m)

find_package(Threads REQUIRED)
# the rules' own test: deterministic whatever the number of threads, and
# after a save and load; faith, prayers, plagues and resting powers happen
add_executable(firmament-simtest tests/simtest.c sim.c society.c politics.c names.c world.c)
target_link_libraries(firmament-simtest PRIVATE Threads::Threads)
# a network game: a host and a late joiner over loopback stay identical
add_executable(firmament-nettest tests/nettest.c net.c sim.c society.c politics.c names.c world.c)
target_link_libraries(firmament-nettest PRIVATE Threads::Threads)
# the art, drawn to image files to look at without EncoreOS
add_executable(firmament-rendertest tests/rendertest.c render.c art.c sim.c society.c politics.c names.c world.c)
target_link_libraries(firmament-rendertest PRIVATE Threads::Threads m)
