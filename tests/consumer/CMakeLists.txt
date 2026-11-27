# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# A minimal parent project that consumes cbor-codec as a subdirectory. Driven by ctest from the
# main build (see ../CMakeLists.txt); not meant to be configured by hand.
cmake_minimum_required(VERSION 3.28)
project(consumer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)   # deliberately newer than the library's own C++17
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# C++20 targets get C++20-module scanning by default under Ninja and Visual Studio (CMP0155),
# which with Clang needs clang-scan-deps, not always installed. Nothing here uses modules.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

include(CTest)   # defines BUILD_TESTING, ON by default: the library must leave it alone
# A parent with a TinyCBOR of its own: its target name must not clash with anything the library
# defines, and the library must not pick it up.
add_library(tinycbor INTERFACE)
# The parent also configures its TinyCBOR for every target: upstream's configuration macros must
# not reach the library's copy (main.cpp checks the nesting limit).
add_compile_definitions(CBOR_NO_PARSER_API CBOR_PARSER_MAX_RECURSIONS=4)
# As a subproject, the library uses the dependency target its parent defines.
find_package(tl-expected REQUIRED)
find_package(secure-buffer 0.11.0 REQUIRED)
# A parent variable of the same name as the one cmake/version.cmake takes in script mode: the
# library must still read its own version.h, not this.
set(CBOR_CODEC_VERSION_HEADER ${CMAKE_CURRENT_SOURCE_DIR}/no-such-version.h)
add_subdirectory(${CBOR_CODEC_ROOT} cbor-codec)
if(NOT BUILD_TESTING)
    message(FATAL_ERROR "cbor-codec clobbered the parent's BUILD_TESTING")
endif()

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE safeheron::cbor-codec)
# The main build runs the program through this project's CTest (testing is on via include(CTest)).
add_test(NAME consumer COMMAND consumer)
