# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# A downstream project that uses the installed package and nothing else: find_package(cbor-codec)
# and safeheron::cbor-codec. Driven by ctest from the main build (see ../CMakeLists.txt); not
# meant to be configured by hand.
cmake_minimum_required(VERSION 3.28)
project(install_consumer LANGUAGES C CXX)

# The library is built as C++17; a C++20 downstream uses the same package.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# C++20 targets get C++20-module scanning by default under Ninja and Visual Studio (CMP0155),
# which with Clang needs clang-scan-deps, not always installed. Nothing here uses modules.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# The installed layout: the library's headers with TinyCBOR's three under cbor-codec/tinycbor/,
# both licenses, and none of the dependencies' or the tests' headers.
foreach(path
        include/cbor-codec/cbor.h
        include/cbor-codec/tinycbor/cbor.h
        include/cbor-codec/tinycbor/tinycbor-export.h
        include/cbor-codec/tinycbor/tinycbor-version.h
        share/doc/cbor-codec/LICENSE
        share/doc/cbor-codec/tinycbor/LICENSE)
    if(NOT EXISTS "${CBOR_CODEC_INSTALL_PREFIX}/${path}")
        message(FATAL_ERROR "not installed: ${CBOR_CODEC_INSTALL_PREFIX}/${path}")
    endif()
endforeach()
foreach(path include/tl include/secure-buffer include/gtest include/gmock)
    if(EXISTS "${CBOR_CODEC_INSTALL_PREFIX}/${path}")
        message(FATAL_ERROR "must not be installed: ${CBOR_CODEC_INSTALL_PREFIX}/${path}")
    endif()
endforeach()
# Headers only: no stray file of the source tree (.DS_Store, an editor's backup) goes along.
file(GLOB_RECURSE installed LIST_DIRECTORIES false "${CBOR_CODEC_INSTALL_PREFIX}/include/*")
foreach(path IN LISTS installed)
    if(NOT path MATCHES "\\.(h|hpp|inl)$")
        message(FATAL_ERROR "not a header, must not be installed: ${path}")
    endif()
endforeach()

# Before 1.0 any minor release may break the API, so a package satisfies requests for its own
# minor version only: a 0.2.x package must not be found for find_package(cbor-codec 0.1). Seen
# from this package: a 0.<n>.x package must not satisfy 0.<n-1>, which SameMajorVersion allows.
string(REGEX MATCH "^([0-9]+)\\.([0-9]+)" version "${CBOR_CODEC_EXPECTED_VERSION}")
if(CMAKE_MATCH_1 EQUAL 0 AND CMAKE_MATCH_2 GREATER 0)
    math(EXPR older_minor "${CMAKE_MATCH_2} - 1")
    find_package(cbor-codec 0.${older_minor} QUIET)
    if(cbor-codec_FOUND)
        message(FATAL_ERROR
            "a ${CBOR_CODEC_EXPECTED_VERSION} package must not satisfy 0.${older_minor}")
    endif()
endif()
find_package(cbor-codec ${CBOR_CODEC_EXPECTED_VERSION} REQUIRED)

add_executable(install_consumer main.cpp)
target_link_libraries(install_consumer PRIVATE safeheron::cbor-codec)
target_compile_definitions(install_consumer PRIVATE
    CBOR_CODEC_EXPECTED_VERSION="${CBOR_CODEC_EXPECTED_VERSION}")

enable_testing()
add_test(NAME install_consumer COMMAND install_consumer)
