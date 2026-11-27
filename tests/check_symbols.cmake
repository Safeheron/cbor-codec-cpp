# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# Symbol check of libcbor-codec.a (USAGE.md §8.3). Run by ctest:
#   cmake -DNM=<nm> -DARCHIVE=<libcbor-codec.a> [-DMACHO=ON] -P check_symbols.cmake
#   cmake -DLISTING=<saved nm -g output> [-DMACHO=ON] -P check_symbols.cmake   (a test of it)
# - Every global symbol defined by the vendored TinyCBOR's objects carries the sfh_cbor_ prefix,
#   whatever it is called upstream: a symbol upstream adds later is caught too.
# - Nothing in the whole archive, weak copies of inline functions included, defines a cbor_ name.
# - The archive does contain TinyCBOR: three functions it must define.
# Mach-O adds one leading underscore to every name the compiler emits: with MACHO on it is taken
# off first, so the rules below see C names (C++ mangled names) on every platform.
# Both forms of archive member header are handled: GNU "member.o:" and Mach-O/LLVM
# "archive(member.o):".
cmake_minimum_required(VERSION 3.28)

if(DEFINED LISTING)
    # A saved listing: names no build here produces, Mach-O's on Linux or a leaked one.
    file(READ "${LISTING}" out)
    set(ARCHIVE "${LISTING}")
else()
    execute_process(COMMAND "${NM}" -g "${ARCHIVE}" OUTPUT_VARIABLE out RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "${NM} failed on ${ARCHIVE}")
    endif()
endif()

string(REPLACE "\n" ";" lines "${out}")
set(member "")
set(tinycbor_members "")
set(defined "")
foreach(line IN LISTS lines)
    if(line MATCHES "^(.*\\()?([^()]+\\.o)\\)?:$")
        set(member "${CMAKE_MATCH_2}")
        if(member MATCHES "^cbor(encoder|parser|validation)\\.c\\.o$")
            list(APPEND tinycbor_members "${member}")
        endif()
    # "<value> <type> <name>"; U, w and v are undefined (weak) references, not definitions.
    elseif(line MATCHES "^[0-9a-fA-F]+ ([A-Za-z]) (.+)$")
        set(type "${CMAKE_MATCH_1}")
        set(name "${CMAKE_MATCH_2}")
        if(type MATCHES "^[Uwv]$")
            continue()
        endif()
        # Exactly one: REGEX REPLACE "^_" would strip them all, as ^ matches again after each.
        if(MACHO AND name MATCHES "^_")
            string(SUBSTRING "${name}" 1 -1 name)
        endif()
        # First, before any name is skipped: TinyCBOR's internal names begin with _cbor_.
        if(name MATCHES "^_*cbor_")
            message(SEND_ERROR "${member} defines '${name}', an unprefixed TinyCBOR-style name")
        endif()
        # Names beginning with two underscores are reserved for the implementation (C and C++
        # alike): what the compiler, a sanitizer or a profiler adds to every object
        # (__x86.get_pc_thunk.* on 32-bit x86, Clang ASan's ___asan_globals_registered,
        # __odr_asan_gen_*), hidden and merged across the link. They are exempt from the prefix
        # check only.
        if(name MATCHES "^__")
            continue()
        endif()
        list(APPEND defined "${name}")
        if(member MATCHES "^cbor(encoder|parser|validation)\\.c\\.o$" AND NOT name MATCHES "^_?sfh_cbor_")
            message(SEND_ERROR "${member} defines '${name}', which lacks the sfh_cbor_ prefix")
        endif()
    endif()
endforeach()

list(REMOVE_DUPLICATES tinycbor_members)
list(LENGTH tinycbor_members n)
if(NOT n EQUAL 3)
    message(SEND_ERROR "expected TinyCBOR's 3 objects in ${ARCHIVE}, found: ${tinycbor_members}")
endif()
foreach(f sfh_cbor_parser_init sfh_cbor_encoder_init sfh_cbor_value_validate)
    if(NOT f IN_LIST defined)
        message(SEND_ERROR "${ARCHIVE} does not define ${f}")
    endif()
endforeach()
