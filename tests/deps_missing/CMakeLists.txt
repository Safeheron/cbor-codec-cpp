# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# A parent project that adds cbor-codec without defining the dependency target it must provide:
# configuring must fail and name what is missing. Driven by ctest from the main build (see
# ../CMakeLists.txt); not meant to be configured by hand.
cmake_minimum_required(VERSION 3.28)
project(deps_missing LANGUAGES C CXX)

# With DEPS_MISSING_DEFINE_EXPECTED, the parent defines tl::expected, so the next dependency,
# secure-buffer, is the one found missing.
if(DEPS_MISSING_DEFINE_EXPECTED)
    find_package(tl-expected REQUIRED)
endif()
add_subdirectory(${CBOR_CODEC_ROOT} cbor-codec)
