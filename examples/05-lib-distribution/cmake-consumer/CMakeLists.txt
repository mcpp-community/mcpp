# A consumer that is not built by mcpp: CMake 4.3 or later finds the package
# `mcpp pack` wrote through the CPS description each leg carries
# (lib/<triple>/cps/mathkit/mathkit.cps). Configure with the leg's directory as
# the prefix:
#
#   cmake -G Ninja -S . -B build -DCMAKE_PREFIX_PATH=<producer>/target/dist/mathkit-0.1.0-<tag>/lib/<triple>
#   cmake --build build && ./build/consume-c && ./build/consume-modules
cmake_minimum_required(VERSION 4.3)
project(cmake_consumer LANGUAGES C CXX)

find_package(mathkit REQUIRED)

# The header interface, from C.
add_executable(consume-c main.c)
target_link_libraries(consume-c mathkit::mathkit)

# The module interface, a component of its own: the `.cps` names the package's
# module units, CMake compiles them for this program, and their code is the
# library's.
add_executable(consume-modules main.cpp)
target_link_libraries(consume-modules mathkit::modules)
