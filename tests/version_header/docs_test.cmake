# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# The documents cannot take the version from version.h, so they are checked against it: every
# "find_package(cbor-codec X.Y" (or X.Y.Z) in README.md, USAGE.md and PITFALLS.md must name the
# current minor version (or the current version). Before 1.0 a package satisfies requests for its
# own minor version only, so a stale number there is an instruction that fails. Run as
#   cmake -DROOT=<repository root> -P docs_test.cmake
cmake_minimum_required(VERSION 3.28)

if(NOT ROOT)
    message(FATAL_ERROR "usage: cmake -DROOT=<repository root> -P docs_test.cmake")
endif()
include(${ROOT}/cmake/version.cmake)
string(REGEX MATCH "^[0-9]+\\.[0-9]+" minor_version "${CBOR_CODEC_VERSION}")

set(found 0)
set(problems "")
foreach(document README.md USAGE.md PITFALLS.md)
    file(READ ${ROOT}/${document} text)
    string(REGEX MATCHALL "find_package\\(cbor-codec[ \t]+[0-9][0-9.]*" requests "${text}")
    foreach(request IN LISTS requests)
        math(EXPR found "${found} + 1")
        string(REGEX REPLACE ".*[ \t]" "" version "${request}")
        if(NOT version STREQUAL minor_version AND NOT version STREQUAL CBOR_CODEC_VERSION)
            list(APPEND problems "${document}: ${request}")
        endif()
    endforeach()
endforeach()

if(found EQUAL 0)
    message(FATAL_ERROR "No find_package(cbor-codec <version> found in the documents: the "
                        "pattern no longer matches how they are written")
endif()
if(problems)
    list(JOIN problems "\n  " problems)
    message(FATAL_ERROR "The version is ${CBOR_CODEC_VERSION}, so the documents must request "
                        "${minor_version} (or ${CBOR_CODEC_VERSION}):\n  ${problems}")
endif()
