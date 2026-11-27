# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# The rename rules for the vendored TinyCBOR, in one place. update.cmake includes this file to
# generate the vendored copy; test-upstream.sh runs it as a script to rename a whole upstream
# tree, so that upstream's own tests run on code renamed by exactly the same rules:
#
#   cmake -DTREE=<upstream tree> -P third_party/tinycbor/rename.cmake
#
# Each rule replaces a prefix only where a name starts, i.e. after a character that cannot be
# part of an identifier. CMake regexes have no word boundary, so that character is captured and
# put back, and a newline is prepended so that a name at the very start of the text has one too.
# The rules apply to the whole text, comments and #include file names included.
cmake_minimum_required(VERSION 3.28)

set(SFH_RENAME_RULES
    "_cbor_"    "_sfh_cbor_"
    "cbor_"     "sfh_cbor_"
    "Cbor"      "SfhCbor"
    "TINYCBOR_" "SFH_TINYCBOR_"
    "CBOR_"     "SFH_CBOR_")

# Sets OUT_VAR to TEXT with the rules applied. Fails if anything that starts like a TinyCBOR name
# is left over.
function(sfh_rename text out_var)
    set(b "([^A-Za-z0-9_])")
    set(t "\n${text}")
    set(rules ${SFH_RENAME_RULES})
    while(rules)
        list(POP_FRONT rules old new)
        string(REGEX REPLACE "${b}${old}" "\\1${new}" t "${t}")
    endwhile()
    string(REGEX MATCH "${b}(_?cbor_|Cbor|CBOR_|TINYCBOR_)[A-Za-z0-9_]*" left "${t}")
    if(left)
        message(FATAL_ERROR "name left without the prefix:${left}")
    endif()
    string(SUBSTRING "${t}" 1 -1 t)
    set(${out_var} "${t}" PARENT_SCOPE)
endfunction()

# Script mode: rename every C, C++ and CMake file under TREE in place.
if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    if(NOT DEFINED TREE OR NOT IS_DIRECTORY "${TREE}")
        message(FATAL_ERROR "usage: cmake -DTREE=<upstream tree> -P ${CMAKE_CURRENT_LIST_FILE}")
    endif()
    file(GLOB_RECURSE files "${TREE}/*.c" "${TREE}/*.h" "${TREE}/*.cpp" "${TREE}/*.in"
         "${TREE}/CMakeLists.txt" "${TREE}/*.cmake")
    foreach(f IN LISTS files)
        file(READ "${f}" text)
        sfh_rename("${text}" renamed)
        file(WRITE "${f}" "${renamed}")
    endforeach()
    list(LENGTH files n)
    message(STATUS "renamed ${n} files under ${TREE}")
endif()
