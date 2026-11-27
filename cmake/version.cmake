# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# Reads the library's version from the three number macros in include/cbor-codec/version.h, the
# one place it is written. Every other reader goes through this file, so the rule exists once.
#
# include()d (CMakeLists.txt, before project(); or another script): sets CBOR_CODEC_VERSION to
# "MAJOR.MINOR.PATCH" from the library's own header, whatever CBOR_CODEC_VERSION_HEADER may be
# set to around it. When configuring a project, the header becomes a configure dependency, so a
# changed version reconfigures the build.
#
# Run as a script, it prints the version and nothing else on standard output:
#   cmake [-DCBOR_CODEC_VERSION_HEADER=<header>] -P cmake/version.cmake
#
# A header without exactly one line "#define CBOR_CODEC_VERSION_<PART> <number>" for each part
# (MAJOR, MINOR, PATCH), the number being 0 or digits not starting with 0, stops with an error.
block(SCOPE_FOR VARIABLES PROPAGATE CBOR_CODEC_VERSION)
    set(header ${CMAKE_CURRENT_LIST_DIR}/../include/cbor-codec/version.h)
    if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE AND CBOR_CODEC_VERSION_HEADER)
        set(header ${CBOR_CODEC_VERSION_HEADER})
    endif()
    get_filename_component(header "${header}" ABSOLUTE)

    # file(STRINGS) drops the line ends, \r included. Every #define or #undef of a version macro
    # counts, indented or not (clang-format indents directives inside #if), so that a second
    # definition the compiler may take stops the build instead of being skipped here. A comment
    # line is not a directive.
    file(STRINGS "${header}" lines
         REGEX "^[ \t]*#[ \t]*(define|undef)[ \t]+CBOR_CODEC_VERSION_(MAJOR|MINOR|PATCH)")
    set(numbers "")
    foreach(part MAJOR MINOR PATCH)
        set(name CBOR_CODEC_VERSION_${part})
        set(found "")
        foreach(line IN LISTS lines)
            if(line MATCHES "^[ \t]*#[ \t]*(define|undef)[ \t]+${name}([ \t]|$)")
                list(APPEND found "${line}")
            endif()
        endforeach()
        list(LENGTH found count)
        set(form "^#define[ \t]+${name}[ \t]+(0|[1-9][0-9]*)[ \t]*$")
        if(NOT count EQUAL 1 OR NOT found MATCHES "${form}")
            if(count EQUAL 0)
                set(problem "no line defines ${name}")
            elseif(count GREATER 1)
                set(problem "${name} is defined ${count} times")
            else()
                set(problem "${name} is defined as '${found}'")
            endif()
            message(FATAL_ERROR "${header}: ${problem}. The version is written as one line "
                    "\"#define ${name} <number>\" for each of MAJOR, MINOR and PATCH, starting at "
                    "the beginning of the line, where a number is 0 or digits not starting with 0 "
                    "(no suffix, no parentheses, no comment after it).")
        endif()
        list(APPEND numbers ${CMAKE_MATCH_1})
    endforeach()
    list(JOIN numbers . CBOR_CODEC_VERSION)

    if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
        # message() writes to standard error; the version goes to standard output alone.
        execute_process(COMMAND ${CMAKE_COMMAND} -E echo ${CBOR_CODEC_VERSION})
    elseif(NOT CMAKE_SCRIPT_MODE_FILE)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${header}")
    endif()
endblock()
