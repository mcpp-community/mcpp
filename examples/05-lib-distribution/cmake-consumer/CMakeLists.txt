# A consumer that is not built by mcpp: CMake 4.3 or later finds the package
# `mcpp pack` wrote through the CPS description each leg carries
# (lib/<triple>/cps/mathkit/mathkit.cps). Configure with the leg's directory as
# the prefix:
#
#   cmake -S . -B build -DCMAKE_PREFIX_PATH=<producer>/target/dist/mathkit-0.1.0-<tag>/lib/<triple>
#   cmake --build build && ./build/consume-c
cmake_minimum_required(VERSION 4.3)
project(cmake_consumer LANGUAGES C CXX)

find_package(mathkit REQUIRED)

# The archive holds C++ objects (`link_languages = ["cpp"]`), so CMake links
# the program with the C++ driver; the program itself is C.
add_executable(consume-c main.c)
target_link_libraries(consume-c mathkit::mathkit)
