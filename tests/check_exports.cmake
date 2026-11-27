# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

# Export check of the shared object of test_shared_object. Run by ctest on ELF
# platforms:  cmake -DNM=<nm> -DLIBRARY=<shared object> -P check_exports.cmake
# The renamed TinyCBOR symbols may be exported, as the library's own are; an unprefixed cbor_
# name may not.
cmake_minimum_required(VERSION 3.28)

execute_process(COMMAND "${NM}" -D --defined-only "${LIBRARY}" OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${NM} failed on ${LIBRARY}")
endif()
string(REPLACE "\n" ";" lines "${out}")
foreach(line IN LISTS lines)
    if(line MATCHES "^[0-9a-fA-F]+ [A-Za-z] (_?cbor_.*)$")
        message(SEND_ERROR "${LIBRARY} exports '${CMAKE_MATCH_1}', an unprefixed TinyCBOR-style name")
    endif()
endforeach()
if(NOT out MATCHES "roundtrip_in_shared_object")
    message(SEND_ERROR "${LIBRARY} does not export roundtrip_in_shared_object")
endif()
