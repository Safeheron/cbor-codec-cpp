# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# Installs the library's dependencies, tl::expected and secure-buffer, at the versions it is tested
# with, into PREFIX. The library's own build never downloads them; configure it with
# -DCMAKE_PREFIX_PATH=<PREFIX> afterwards.
#
#   cmake -DPREFIX=<dir> [-DCMAKE_BUILD_TYPE=<type>] [-DCMAKE_TOOLCHAIN_FILE=<file>]
#         [-DCMAKE_C_COMPILER=<cc>] [-DCMAKE_CXX_COMPILER=<cxx>] [-DCMAKE_C_FLAGS=<flags>]
#         [-DCMAKE_CXX_FLAGS=<flags>] [-DCMAKE_MSVC_RUNTIME_LIBRARY=<runtime>]
#         [-DCMAKE_POSITION_INDEPENDENT_CODE=<bool>] [-DCMAKE_OSX_ARCHITECTURES=<archs>]
#         [-DDEPS_EXTRA_ARGS=<list>] -P scripts/install-deps.cmake
#
# secure-buffer is a static library, so the dependencies are compiled, and compiled for one build
# configuration: pass the same compiler, toolchain file, build type and flags as to the
# library's own configure, and use one PREFIX per configuration (architecture, runtime library,
# flags). Keeping configurations apart is a rule for managing builds, not a claim that every two
# configurations produce incompatible binaries. Each CMAKE_* variable above is passed on to every
# dependency's configure when it is set; DEPS_EXTRA_ARGS is appended as is. CMAKE_BUILD_TYPE
# defaults to Release and is also the --config of the build and install steps.
#
# Each tarball is downloaded, checked against its pinned SHA-256, configured without its own
# tests, examples and packaging, built and installed. A relative PREFIX or toolchain file is
# relative to the current directory. The work is done in <PREFIX>/.cbor-codec-deps-tmp, removed at
# the end: PREFIX is writable anyway, while the source tree may not be. Any other way of
# installing them works as well, as long as find_package() finds them.
cmake_minimum_required(VERSION 3.28)

if(NOT DEFINED PREFIX OR PREFIX STREQUAL "")
    message(FATAL_ERROR "PREFIX is required: cmake -DPREFIX=<dir> -P scripts/install-deps.cmake")
endif()
file(TO_CMAKE_PATH "${PREFIX}" PREFIX)
cmake_path(ABSOLUTE_PATH PREFIX NORMALIZE)   # against the current directory in script mode

if(NOT DEFINED CMAKE_BUILD_TYPE OR CMAKE_BUILD_TYPE STREQUAL "")
    set(CMAKE_BUILD_TYPE Release)
endif()
if(DEFINED CMAKE_TOOLCHAIN_FILE AND NOT CMAKE_TOOLCHAIN_FILE STREQUAL "")
    file(TO_CMAKE_PATH "${CMAKE_TOOLCHAIN_FILE}" CMAKE_TOOLCHAIN_FILE)
    cmake_path(ABSOLUTE_PATH CMAKE_TOOLCHAIN_FILE NORMALIZE)
endif()

# What every dependency is configured with: the build configuration, passed on as given.
set(configuration_args "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}")
foreach(variable CMAKE_TOOLCHAIN_FILE CMAKE_C_COMPILER CMAKE_CXX_COMPILER CMAKE_C_FLAGS
                 CMAKE_CXX_FLAGS CMAKE_MSVC_RUNTIME_LIBRARY CMAKE_POSITION_INDEPENDENT_CODE
                 CMAKE_OSX_ARCHITECTURES)
    if(DEFINED ${variable})
        # Escaped, so that a list value (CMAKE_OSX_ARCHITECTURES=arm64;x86_64) stays one argument.
        string(REPLACE ";" "\\;" value "${${variable}}")
        list(APPEND configuration_args "-D${variable}=${value}")
    endif()
endforeach()
list(APPEND configuration_args ${DEPS_EXTRA_ARGS})

# name, version, URL, SHA-256, and the options that keep the dependency's build to the library
# and its install rules (tl-expected's tests would download Catch2; EXPECTED_BUILD_PACKAGE sets
# up CPack; secure-buffer's tests would download GoogleTest).
set(deps tl-expected secure-buffer)

set(tl-expected_version 1.3.1)
set(tl-expected_url "https://github.com/TartanLlama/expected/archive/refs/tags/v1.3.1.tar.gz")
set(tl-expected_sha256 9a04f4f472fbb5c30bf60402f1ca626c4a76987f867978d0b8a35d7ab3fb8fe7)
set(tl-expected_options -DBUILD_TESTING=OFF -DEXPECTED_BUILD_PACKAGE=OFF)

set(secure-buffer_version 0.11.0)
set(secure-buffer_url "https://github.com/Safeheron/secure-buffer-cpp/archive/refs/tags/v0.11.0.tar.gz")
set(secure-buffer_sha256 26e7ec4c34e5c5ebcdec616926e653bddff960fc1414a9c6a7f8ea8a07daa557)
set(secure-buffer_options -DSECURE_BUFFER_BUILD_TESTS=OFF)

set(work "${PREFIX}/.cbor-codec-deps-tmp")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")

foreach(name IN LISTS deps)
    set(tarball "${work}/${name}.tar.gz")
    file(DOWNLOAD "${${name}_url}" "${tarball}"
        EXPECTED_HASH SHA256=${${name}_sha256}
        TLS_VERIFY ON
        STATUS status)
    list(GET status 0 code)
    if(NOT code EQUAL 0)
        list(GET status 1 reason)
        message(FATAL_ERROR "Downloading ${${name}_url} failed: ${reason}")
    endif()

    set(extracted "${work}/${name}-src")
    file(ARCHIVE_EXTRACT INPUT "${tarball}" DESTINATION "${extracted}")
    file(GLOB source_dir LIST_DIRECTORIES true "${extracted}/*")
    list(LENGTH source_dir count)
    if(NOT count EQUAL 1)
        message(FATAL_ERROR "${tarball} does not unpack to a single directory")
    endif()

    set(build_dir "${work}/${name}-build")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${source_dir}" -B "${build_dir}"
                ${configuration_args} ${${name}_options}
        COMMAND_ERROR_IS_FATAL ANY)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${build_dir}" --config "${CMAKE_BUILD_TYPE}" --parallel
        COMMAND_ERROR_IS_FATAL ANY)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --install "${build_dir}" --config "${CMAKE_BUILD_TYPE}"
                --prefix "${PREFIX}"
        COMMAND_ERROR_IS_FATAL ANY)
    message(STATUS "${name} ${${name}_version} installed (${CMAKE_BUILD_TYPE})")
endforeach()

file(REMOVE_RECURSE "${work}")
message(STATUS "Dependencies installed in ${PREFIX}. Configure cbor-codec with -DCMAKE_PREFIX_PATH=\"${PREFIX}\"")
