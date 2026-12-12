# examples/CMakeLists.txt — how an external project consumes libeafrdt.
#
# Two ways in, both covered here:
#   1. find_package(eafrdt)   — uses the installed package config (eafrdt::eafrdt)
#   2. add_subdirectory(..)   — in-tree build against the live target
#
# Standalone use:
#   cmake -S examples -B build-examples -G Ninja \
#         -DCMAKE_C_COMPILER=C:/msys64/clang64/bin/clang.exe \
#         -DCMAKE_PREFIX_PATH=<install-prefix>
cmake_minimum_required(VERSION 3.20)
project(eafrdt_examples LANGUAGES C)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(MSVC)
    message(FATAL_ERROR "libeafrdt is C23; use GCC or Clang (MSYS2 clang64).")
endif()

if(NOT TARGET eafrdt::eafrdt)
    find_package(eafrdt 1.0 REQUIRED)
endif()

add_executable(eafrdt-consumer consumer.c)
target_link_libraries(eafrdt-consumer PRIVATE eafrdt::eafrdt)
