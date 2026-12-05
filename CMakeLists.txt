# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28)
# The version is written in include/cbor-codec/version.h only; this sets CBOR_CODEC_VERSION from it.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.cmake)
project(cbor-codec
    VERSION ${CBOR_CODEC_VERSION}
    LANGUAGES C CXX
    DESCRIPTION "C++17 wrapper and type mapping over TinyCBOR"
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CBOR_CODEC_SANITIZE "Build everything with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(CBOR_CODEC_SANITIZE)
    # Must precede the dependency subdirectories so that they are instrumented too. UBSan only
    # reports and carries on by default; -fno-sanitize-recover makes a finding fail the test.
    # The tests hand the same flags to the projects they configure (tests/CMakeLists.txt).
    set(CBOR_CODEC_SANITIZE_FLAGS -fsanitize=address,undefined -fno-sanitize-recover=undefined)
    add_compile_options(${CBOR_CODEC_SANITIZE_FLAGS} -fno-omit-frame-pointer)
    add_link_options(${CBOR_CODEC_SANITIZE_FLAGS})
endif()

# Deepest nesting parse() accepts: containers and tags each count one level, the root is level 1,
# and the item at this depth is rejected with nesting_too_deep. It also sets the vendored
# TinyCBOR's SFH_CBOR_PARSER_MAX_RECURSIONS, so the engine and the library's error locator agree.
# Decoding a recursive type uses stack in proportion to depth, about 0.3-0.4 MB at the default
# limit with GCC: lower it for small stacks.
set(CBOR_CODEC_MAX_NESTING 256 CACHE STRING
    "Deepest nesting parse() accepts; containers and tags each count one level")
if(NOT CBOR_CODEC_MAX_NESTING MATCHES "^[0-9]+$" OR CBOR_CODEC_MAX_NESTING LESS 2)
    message(FATAL_ERROR
        "CBOR_CODEC_MAX_NESTING must be an integer of at least 2, got '${CBOR_CODEC_MAX_NESTING}'")
endif()

# tl::expected (Result<T>) is installed separately; the build never downloads it. Top-level, it
# is found as an installed package (scripts/install-deps.cmake installs the tested version). As a
# subproject, the parent defines the target before adding this library, and the library uses
# that one, so the whole program has one copy.
if(PROJECT_IS_TOP_LEVEL)
    find_package(tl-expected QUIET)
    if(NOT tl-expected_FOUND)
        message(FATAL_ERROR "cbor-codec needs tl-expected, which was not found. Install it with "
            "cmake -DPREFIX=<dir> -P scripts/install-deps.cmake and configure with "
            "-DCMAKE_PREFIX_PATH=<dir>, or point CMAKE_PREFIX_PATH at an existing installation.")
    endif()
elseif(NOT TARGET tl::expected)
    message(FATAL_ERROR "cbor-codec needs tl::expected, which the parent project does not "
        "define. Define it before adding cbor-codec, for example with find_package(tl-expected).")
endif()

# secure-buffer (its span is the library's ByteView / MutableByteView) the same way: a static
# library, installed separately for each build configuration by scripts/install-deps.cmake. Before
# 1.0 it is compatible within a minor version only, so 0.12.0 means 0.12.x.
if(PROJECT_IS_TOP_LEVEL)
    find_package(secure-buffer 0.12.0 QUIET)
    if(NOT secure-buffer_FOUND)
        # QUIET hides why: name the versions found and rejected, if any.
        set(rejected "")
        if(secure-buffer_CONSIDERED_VERSIONS)
            set(rejected " (found only ${secure-buffer_CONSIDERED_VERSIONS}, another minor version)")
        endif()
        message(FATAL_ERROR "cbor-codec needs secure-buffer 0.12.x, which was not found${rejected}. "
            "Install it with cmake -DPREFIX=<dir> -P scripts/install-deps.cmake and configure with "
            "-DCMAKE_PREFIX_PATH=<dir>, or point CMAKE_PREFIX_PATH at an existing installation.")
    endif()
elseif(NOT TARGET safeheron::secure-buffer)
    message(FATAL_ERROR "cbor-codec needs safeheron::secure-buffer, which the parent project does "
        "not define. Define it before adding cbor-codec, for example with "
        "find_package(secure-buffer) or add_subdirectory().")
endif()

# TinyCBOR: the vendored copy in which every name carries the sfh_ prefix
# (third_party/tinycbor/README.md), so that it never clashes with libcbor or another TinyCBOR in
# the same program. An object library: its objects become part of libcbor-codec.a, so the
# archive is the whole library and there is no separate TinyCBOR archive to forget or swap.
add_library(cbor-codec-tinycbor OBJECT
    third_party/tinycbor/src/cborencoder.c
    third_party/tinycbor/src/cborparser.c
    third_party/tinycbor/src/cborvalidation.c
)
# Built as upstream builds these files: C99 without extensions, upstream's warning options, and
# three separate translation units whatever the parent asks for (no unity build), the form
# third_party/tinycbor/check.sh compares with upstream.
set_target_properties(cbor-codec-tinycbor PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    UNITY_BUILD OFF
)
target_compile_options(cbor-codec-tinycbor PRIVATE
    $<$<C_COMPILER_ID:MSVC>:/W3>
    $<$<NOT:$<C_COMPILER_ID:MSVC>>:-Wall -Wextra -Werror=format-security
        -Werror=incompatible-pointer-types -Werror=implicit-function-declaration
        -Werror=int-conversion>
)
# The public include root is SYSTEM, like the dependencies' headers. The sources find
# "cbor.h" through the PRIVATE directory, which no consumer sees: a bare <cbor.h> anywhere else
# never means this copy.
target_include_directories(cbor-codec-tinycbor SYSTEM PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/tinycbor/include>
)
target_include_directories(cbor-codec-tinycbor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/tinycbor/include/cbor-codec/tinycbor
)
# PRIVATE: only TinyCBOR's sources read it, not its public headers.
target_compile_definitions(cbor-codec-tinycbor PRIVATE
    SFH_CBOR_PARSER_MAX_RECURSIONS=${CBOR_CODEC_MAX_NESTING})

add_library(cbor-codec STATIC
    src/version.cpp
    src/format_error.cpp
    src/parse.cpp
    src/value_view.cpp
    src/utf8.cpp
    src/encoder.cpp
)
add_library(safeheron::cbor-codec ALIAS cbor-codec)

target_include_directories(cbor-codec PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
# TinyCBOR is part of this target rather than a dependency of it, so that cbor-codec is the only
# target to export: its objects go into libcbor-codec.a, and its public include root is stated
# here. PUBLIC: the public headers include <cbor-codec/tinycbor/cbor.h> (detail/cursor.h,
# detail/output.h, detail/encoder_frame.h), so that directory must reach every consumer. Once
# installed, the headers sit under the library's own include directory (see install below).
target_sources(cbor-codec PRIVATE $<TARGET_OBJECTS:cbor-codec-tinycbor>)
target_include_directories(cbor-codec SYSTEM PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/tinycbor/include>
)
target_link_libraries(cbor-codec PUBLIC tl::expected safeheron::secure-buffer)
target_compile_features(cbor-codec PUBLIC cxx_std_17)
target_compile_definitions(cbor-codec PRIVATE CBOR_CODEC_MAX_NESTING=${CBOR_CODEC_MAX_NESTING})
# The archive ends up in shared objects (an SGX enclave is one, and a consumer may link it into
# its own), which takes position-independent code. On unless the parent project chose otherwise.
if(NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
    set_target_properties(cbor-codec cbor-codec-tinycbor PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# Warnings on the library itself; -Werror only when built top-level (source-distributed library).
if(MSVC)
    target_compile_options(cbor-codec PRIVATE /W4)
    if(PROJECT_IS_TOP_LEVEL)
        target_compile_options(cbor-codec PRIVATE /WX)
    endif()
else()
    target_compile_options(cbor-codec PRIVATE -Wall -Wextra)
    if(PROJECT_IS_TOP_LEVEL)
        target_compile_options(cbor-codec PRIVATE -Werror)
    endif()
endif()

# Install rules and the cbor-codec package, only when built top-level: a parent project that adds
# this library as a subproject installs what it chooses (and GNUInstallDirs would add CMAKE_INSTALL_*
# entries to its cache). One prefix holds one configuration, and downstream projects use the same
# one: on Windows, the runtime library follows it.
if(PROJECT_IS_TOP_LEVEL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)
    set(package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/cbor-codec)

    target_include_directories(cbor-codec PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
    install(TARGETS cbor-codec EXPORT cbor-codecTargets)
    # include/cbor-codec/ and the vendored TinyCBOR's include/cbor-codec/tinycbor/, headers only:
    # a stray file in the source tree (.DS_Store, an editor's backup) is not installed.
    install(DIRECTORY include/ third_party/tinycbor/include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp" PATTERN "*.inl")
    install(EXPORT cbor-codecTargets NAMESPACE safeheron:: DESTINATION ${package_dir})

    configure_package_config_file(cmake/cbor-codecConfig.cmake.in
        ${PROJECT_BINARY_DIR}/cbor-codecConfig.cmake
        INSTALL_DESTINATION ${package_dir})
    # Before 1.0.0 a minor release may break the API, so a package is compatible only within its
    # minor release; from 1.0.0 within its major release. Not ARCH_INDEPENDENT: a static library
    # built for 64 bits is no use to a 32-bit consumer.
    if(PROJECT_VERSION_MAJOR EQUAL 0)
        set(version_compatibility SameMinorVersion)
    else()
        set(version_compatibility SameMajorVersion)
    endif()
    write_basic_package_version_file(${PROJECT_BINARY_DIR}/cbor-codecConfigVersion.cmake
        COMPATIBILITY ${version_compatibility})
    install(FILES ${PROJECT_BINARY_DIR}/cbor-codecConfig.cmake
                  ${PROJECT_BINARY_DIR}/cbor-codecConfigVersion.cmake
        DESTINATION ${package_dir})

    install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR})
    install(FILES third_party/tinycbor/LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR}/tinycbor)
endif()

# Tests only when built top-level. They download googletest; with CBOR_CODEC_BUILD_TESTS off,
# configuring, building and installing the library need no network.
if(PROJECT_IS_TOP_LEVEL)
    option(CBOR_CODEC_BUILD_TESTS "Build the tests; downloads googletest" ON)
    if(CBOR_CODEC_BUILD_TESTS)
        enable_testing()
        add_subdirectory(tests)
    endif()
endif()
