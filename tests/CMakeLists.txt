# Copyright 2026 Safeheron Inc.
# SPDX-License-Identifier: Apache-2.0

include(FetchContent)

# The C++ standard the tests (and googletest) are compiled as. The library itself is always built
# as C++17 (../CMakeLists.txt), so 20 checks, test by test, that C++20 code works against a
# C++17-built library.
set(CBOR_CODEC_TEST_CXX_STANDARD 17 CACHE STRING
    "C++ standard of the tests; the library itself stays C++17")
set_property(CACHE CBOR_CODEC_TEST_CXX_STANDARD PROPERTY STRINGS 17 20 23)
if(NOT CBOR_CODEC_TEST_CXX_STANDARD MATCHES "^(17|20|23)$")
    message(FATAL_ERROR
        "CBOR_CODEC_TEST_CXX_STANDARD must be 17, 20 or 23, got '${CBOR_CODEC_TEST_CXX_STANDARD}'")
endif()
set(CMAKE_CXX_STANDARD ${CBOR_CODEC_TEST_CXX_STANDARD})
# No module scanning for any target here, googletest included: C++20 targets get it by default
# under Ninja and Visual Studio (CMP0155), and with Clang it needs clang-scan-deps, which may not
# be installed. Nothing here uses modules.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

FetchContent_Declare(googletest
    URL      https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7
    SYSTEM EXCLUDE_FROM_ALL
)
block(SCOPE_FOR VARIABLES)   # a dependency's options are normal variables, never written to the cache
    set(INSTALL_GTEST OFF)
    FetchContent_MakeAvailable(googletest)
endblock()

if(MSVC)
    set(TEST_COMPILE_OPTIONS /W4 /WX /permissive-)
else()
    set(TEST_COMPILE_OPTIONS -Wall -Wextra -Werror)
endif()

function(add_cbor_codec_test TEST_NAME TEST_SOURCE)
    add_executable(${TEST_NAME} ${TEST_SOURCE})
    target_link_libraries(${TEST_NAME} PRIVATE safeheron::cbor-codec GTest::gtest_main)
    target_compile_options(${TEST_NAME} PRIVATE ${TEST_COMPILE_OPTIONS})
    target_include_directories(${TEST_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    # Tests that depend on the nesting limit check the configured value, not a constant.
    target_compile_definitions(${TEST_NAME} PRIVATE CBOR_CODEC_MAX_NESTING=${CBOR_CODEC_MAX_NESTING})
    add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
endfunction()

add_cbor_codec_test(test_deps test_deps.cpp)
add_cbor_codec_test(test_version test_version.cpp)
target_compile_definitions(test_version PRIVATE CBOR_CODEC_EXPECTED_VERSION="${PROJECT_VERSION}")
# cmake/version.cmake, which CMakeLists.txt and the release tag check read the version through,
# on headers it must accept and reject.
add_test(NAME version_header_parse
    COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/version-header-parse
            -P ${CMAKE_CURRENT_SOURCE_DIR}/version_header/parse_test.cmake)
# The version numbers the documents give (find_package(cbor-codec X.Y)) match version.h.
add_test(NAME version_docs
    COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/version_header/docs_test.cmake)
add_cbor_codec_test(test_byte_view test_byte_view.cpp)
add_cbor_codec_test(test_error test_error.cpp)
add_cbor_codec_test(test_format_error test_format_error.cpp)
add_cbor_codec_test(test_parse test_parse.cpp)
add_cbor_codec_test(test_value_view_scalars test_value_view_scalars.cpp)
add_cbor_codec_test(test_value_view_strings test_value_view_strings.cpp)
add_cbor_codec_test(test_value_view_tags test_value_view_tags.cpp)
add_cbor_codec_test(test_array_view test_array_view.cpp)
add_cbor_codec_test(test_map_view test_map_view.cpp)
add_cbor_codec_test(test_try test_try.cpp)
add_cbor_codec_test(test_usage_manual_traversal test_usage_manual_traversal.cpp)
add_cbor_codec_test(test_buffer_contract test_buffer_contract.cpp)
# PITFALLS.md's wrong code: compiled with the tests' warnings, never linked or run. Should an entry
# stop compiling, the build fails, and PITFALLS.md must drop or move that entry.
add_library(test_pitfalls OBJECT test_pitfalls.cpp)
target_link_libraries(test_pitfalls PRIVATE safeheron::cbor-codec)
target_compile_options(test_pitfalls PRIVATE ${TEST_COMPILE_OPTIONS})
# The library's headers under <windows.h>-style min and max macros: compiled, never linked or run.
add_library(test_minmax_macros OBJECT test_minmax_macros.cpp)
target_link_libraries(test_minmax_macros PRIVATE safeheron::cbor-codec)
target_compile_options(test_minmax_macros PRIVATE ${TEST_COMPILE_OPTIONS})
add_cbor_codec_test(test_indefinite_length test_indefinite_length.cpp)
add_cbor_codec_test(test_names test_names.cpp)
add_cbor_codec_test(test_tinycbor_boundary test_tinycbor_boundary.cpp)
add_cbor_codec_test(test_utf8 test_utf8.cpp)
add_cbor_codec_test(test_output test_output.cpp)
add_cbor_codec_test(test_encoder test_encoder.cpp)
add_cbor_codec_test(test_encoder_containers test_encoder_containers.cpp)
add_cbor_codec_test(test_codec_encode test_codec_encode.cpp)
# Built in GNU mode (-std=gnu++NN, NN from CBOR_CODEC_TEST_CXX_STANDARD), as a consumer with
# default CMake extensions would be, so the __int128 assertion in it is meaningful.
set_target_properties(test_codec_encode PROPERTIES CXX_EXTENSIONS ON)
add_cbor_codec_test(test_encode test_encode.cpp)
add_cbor_codec_test(test_decode test_decode.cpp)
add_cbor_codec_test(test_codec_std test_codec_std.cpp)
add_cbor_codec_test(test_struct_fields test_struct_fields.cpp)
add_cbor_codec_test(test_struct_elements test_struct_elements.cpp)
add_cbor_codec_test(test_format_error_typed test_format_error_typed.cpp)
add_cbor_codec_test(test_usage_typed test_usage_typed.cpp)
add_cbor_codec_test(test_usage_byte_view test_usage_byte_view.cpp)

# The vendored TinyCBOR is isolated (USAGE.md §8.3): libcbor-codec.a defines no unprefixed cbor_
# name, and every symbol of TinyCBOR's objects has the prefix. Needs nm; MSVC has none.
if(CMAKE_NM AND NOT MSVC)
    add_test(NAME symbols_isolated
        COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DARCHIVE=$<TARGET_FILE:cbor-codec>
                -DMACHO=$<BOOL:${APPLE}> -P ${CMAKE_CURRENT_SOURCE_DIR}/check_symbols.cmake)
endif()
# The check itself, on a saved Mach-O listing no build here produces: both leaked names are
# reported by their C names, under the rule each one breaks; the implementation's reserved names
# are not reported (looked for in a quoted name only: each message starts with the script's path),
# and the listing is otherwise complete. CMake wraps the messages, so words may be separated by a
# newline.
set(macho_listing_check ${CMAKE_COMMAND}
    -DLISTING=${CMAKE_CURRENT_SOURCE_DIR}/symbols/macho_leak.txt -DMACHO=ON
    -P ${CMAKE_CURRENT_SOURCE_DIR}/check_symbols.cmake)
add_test(NAME symbols_check_macho_cbor_name COMMAND ${macho_listing_check})
add_test(NAME symbols_check_macho_prefix COMMAND ${macho_listing_check})
set_tests_properties(symbols_check_macho_cbor_name PROPERTIES
    PASS_REGULAR_EXPRESSION "'_cbor_value_leaked',[ \n]+an[ \n]+unprefixed")
set_tests_properties(symbols_check_macho_prefix PROPERTIES
    PASS_REGULAR_EXPRESSION "'_tinycbor_helper',[ \n]+which[ \n]+lacks")
set_tests_properties(symbols_check_macho_cbor_name symbols_check_macho_prefix PROPERTIES
    FAIL_REGULAR_EXPRESSION "'_*asan|not[ \n]+define|expected[ \n]+TinyCBOR")

# A consumer's shared object that links the library statically: it only builds
# with position-independent objects. On ELF platforms, what it exports is checked too.
if(NOT WIN32)
    # Toolchains that build position-independent executables by default link this shared object
    # even from objects compiled without -fPIC, so the library's default is checked as well.
    if(NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
        foreach(target cbor-codec cbor-codec-tinycbor)
            get_target_property(pic ${target} POSITION_INDEPENDENT_CODE)
            if(NOT pic)
                message(FATAL_ERROR "${target} must default to position-independent code")
            endif()
        endforeach()
    endif()
    add_library(cbor_codec_shared_object SHARED shared_object/roundtrip.cpp)
    target_link_libraries(cbor_codec_shared_object PRIVATE safeheron::cbor-codec)
    target_compile_options(cbor_codec_shared_object PRIVATE ${TEST_COMPILE_OPTIONS})
    add_cbor_codec_test(test_shared_object test_shared_object.cpp)
    target_link_libraries(test_shared_object PRIVATE cbor_codec_shared_object)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_NM)
        add_test(NAME shared_object_exports
            COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
                    -DLIBRARY=$<TARGET_FILE:cbor_codec_shared_object>
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/check_exports.cmake)
    endif()
endif()

# Coexistence (USAGE.md §8.3): a libcbor-style library and another TinyCBOR copy, in the same
# program and translation unit as this library. The stand-ins are linked statically and, where
# the platform has symbol interposition, as shared libraries.
function(add_cbor_codec_coexist_test TEST_NAME LINKAGE)
    add_library(${TEST_NAME}_libcbor_style ${LINKAGE} coexist/libcbor_style/cbor.c)
    add_library(${TEST_NAME}_tinycbor_style ${LINKAGE} coexist/tinycbor_style/cbor.c)
    target_include_directories(${TEST_NAME}_tinycbor_style PRIVATE coexist/tinycbor_style)
    add_cbor_codec_test(${TEST_NAME} test_coexist.cpp)
    target_include_directories(${TEST_NAME} PRIVATE coexist/libcbor_style coexist/tinycbor_style)
    target_link_libraries(${TEST_NAME} PRIVATE
        ${TEST_NAME}_libcbor_style ${TEST_NAME}_tinycbor_style)
endfunction()
add_cbor_codec_coexist_test(test_coexist_static STATIC)
if(NOT WIN32)
    add_cbor_codec_coexist_test(test_coexist_shared SHARED)
endif()

# Coexistence with the real libcbor, when it is installed (pkg-config libcbor).
# CI sets CBOR_CODEC_REQUIRE_LIBCBOR so that a missing libcbor fails instead of skipping.
option(CBOR_CODEC_REQUIRE_LIBCBOR "Fail if libcbor, needed by test_coexist_libcbor, is not found" OFF)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(LIBCBOR QUIET IMPORTED_TARGET libcbor)
endif()
if(LIBCBOR_FOUND)
    add_cbor_codec_test(test_coexist_libcbor test_coexist_libcbor.cpp)
    target_link_libraries(test_coexist_libcbor PRIVATE PkgConfig::LIBCBOR)
elseif(CBOR_CODEC_REQUIRE_LIBCBOR)
    message(FATAL_ERROR "CBOR_CODEC_REQUIRE_LIBCBOR is on but libcbor was not found (pkg-config libcbor)")
endif()

# Compile-fail tests: each source must be rejected at compile time with the diagnostic the
# library gives for it. The targets are left out of the normal build; the test builds one and
# passes when the compiler output matches PATTERN (the exit code is ignored). RUN_SERIAL: the
# builds share this build tree.
function(add_cbor_codec_compile_fail_test TEST_NAME TEST_SOURCE PATTERN)
    add_executable(${TEST_NAME} EXCLUDE_FROM_ALL ${TEST_SOURCE})
    target_link_libraries(${TEST_NAME} PRIVATE safeheron::cbor-codec)
    add_test(NAME ${TEST_NAME}
        COMMAND ${CMAKE_COMMAND} --build ${PROJECT_BINARY_DIR} --target ${TEST_NAME}
                --config $<CONFIG>)
    set_tests_properties(${TEST_NAME} PROPERTIES
        PASS_REGULAR_EXPRESSION "${PATTERN}" RUN_SERIAL TRUE)
endfunction()

add_cbor_codec_compile_fail_test(compile_fail_both_tables compile_fail/both_tables.cpp "not both")
add_cbor_codec_compile_fail_test(compile_fail_mixed_keys compile_fail/mixed_keys.cpp "uses one key type")
add_cbor_codec_compile_fail_test(compile_fail_duplicate_key compile_fail/duplicate_key.cpp "a key appears twice")
add_cbor_codec_compile_fail_test(compile_fail_duplicate_member compile_fail/duplicate_member.cpp
    "a member is mapped twice")
add_cbor_codec_compile_fail_test(compile_fail_elements_allow_unknown compile_fail/elements_allow_unknown.cpp
    "applies to cbor_fields\\(\\) only")
add_cbor_codec_compile_fail_test(compile_fail_nullable_not_optional compile_fail/nullable_not_optional.cpp
    "applies only to std::optional members")
add_cbor_codec_compile_fail_test(compile_fail_two_overrides compile_fail/two_overrides.cpp "at most one Codec override")
add_cbor_codec_compile_fail_test(compile_fail_override_wrong_type compile_fail/override_wrong_type.cpp
    "a Codec override needs Result<void> encode")
add_cbor_codec_compile_fail_test(compile_fail_override_wrong_return compile_fail/override_wrong_return.cpp
    "a Codec override needs Result<void> encode")
add_cbor_codec_compile_fail_test(compile_fail_decode_view_type compile_fail/decode_view_type.cpp "encode-only")
add_cbor_codec_compile_fail_test(compile_fail_member_function compile_fail/member_function.cpp
    "not to a member function")
add_cbor_codec_compile_fail_test(compile_fail_inherited_fields compile_fail/inherited_fields.cpp
    "inherits cbor_fields\\(\\) / cbor_elements\\(\\) from a base")
add_cbor_codec_compile_fail_test(compile_fail_inherited_elements compile_fail/inherited_elements.cpp
    "inherits cbor_fields\\(\\) / cbor_elements\\(\\) from a base")
add_cbor_codec_compile_fail_test(compile_fail_foreign_member compile_fail/foreign_member.cpp
    "must name a member of this type")
add_cbor_codec_compile_fail_test(compile_fail_field_in_elements compile_fail/field_in_elements.cpp
    "cbor_elements\\(\\) takes element")
add_cbor_codec_compile_fail_test(compile_fail_element_in_fields compile_fail/element_in_fields.cpp
    "belongs in cbor_elements")
add_cbor_codec_compile_fail_test(compile_fail_nullable_twice compile_fail/nullable_twice.cpp
    "nullable is given more than once")
add_cbor_codec_compile_fail_test(compile_fail_not_default_constructible
    compile_fail/not_default_constructible.cpp "make it default-constructible")
add_cbor_codec_compile_fail_test(compile_fail_array_element_not_default_constructible
    compile_fail/array_element_not_default_constructible.cpp "T must be default-constructible")
add_cbor_codec_compile_fail_test(compile_fail_tuple_element_not_default_constructible
    compile_fail/tuple_element_not_default_constructible.cpp "every element type must be default-constructible")
add_cbor_codec_compile_fail_test(compile_fail_private_table compile_fail/private_table.cpp
    "public static constexpr cbor_fields")
add_cbor_codec_compile_fail_test(compile_fail_private_table_decode compile_fail/private_table_decode.cpp
    "public static constexpr cbor_fields")
add_cbor_codec_compile_fail_test(compile_fail_std_array_as_container compile_fail/std_array_as_container.cpp
    "for a fixed buffer pass cbor::MutableByteView")
add_cbor_codec_compile_fail_test(compile_fail_c_array_as_container compile_fail/c_array_as_container.cpp
    "for a fixed buffer pass cbor::MutableByteView")
add_cbor_codec_compile_fail_test(compile_fail_read_only_span_as_output
    compile_fail/read_only_span_as_output.cpp "for a fixed buffer pass cbor::MutableByteView")
add_cbor_codec_compile_fail_test(compile_fail_read_only_span_as_encoder_output
    compile_fail/read_only_span_as_encoder_output.cpp "for a fixed buffer pass cbor::MutableByteView")
# GCC and Clang print the member pointer in the instantiation note; MSVC may print an offset.
if(MSVC)
    set(IGNORE_ENCODE_PATTERN "this member cannot be encoded")
else()
    set(IGNORE_ENCODE_PATTERN "member_encodable<&CoseSign1::unprotected")
endif()
add_cbor_codec_compile_fail_test(compile_fail_ignore_encode compile_fail/ignore_encode.cpp "${IGNORE_ENCODE_PATTERN}")

# The projects the tests below configure are built like this one: same generator, compilers,
# configuration and flags (the 32-bit job's -m32 travels in the flags). The sanitizer options are
# added here per directory and are not part of the installed package, so they are handed over
# explicitly. Each project is built with --config and runs its program through its own CTest, so
# the tests hold for multi-config generators too, where the program lands in a per-config
# directory.
set(CHILD_C_FLAGS "${CMAKE_C_FLAGS}")
set(CHILD_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
if(CBOR_CODEC_SANITIZE)
    list(JOIN CBOR_CODEC_SANITIZE_FLAGS " " sanitize_flags)
    string(APPEND CHILD_C_FLAGS " ${sanitize_flags} -fno-omit-frame-pointer")
    string(APPEND CHILD_CXX_FLAGS " ${sanitize_flags} -fno-omit-frame-pointer")
endif()
set(CHILD_CONFIGURE_ARGS -G ${CMAKE_GENERATOR})
if(CMAKE_GENERATOR_PLATFORM)
    list(APPEND CHILD_CONFIGURE_ARGS -A ${CMAKE_GENERATOR_PLATFORM})
endif()
if(CMAKE_GENERATOR_TOOLSET)
    list(APPEND CHILD_CONFIGURE_ARGS -T ${CMAKE_GENERATOR_TOOLSET})
endif()
# The build tool this build was given (an IDE's bundled ninja need not be on PATH).
if(CMAKE_MAKE_PROGRAM AND NOT CMAKE_GENERATOR MATCHES "^(Visual Studio|Xcode)")
    list(APPEND CHILD_CONFIGURE_ARGS "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}")
endif()
list(APPEND CHILD_CONFIGURE_ARGS
    -DCMAKE_BUILD_TYPE=$<CONFIG>
    -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
    -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
    "-DCMAKE_C_FLAGS=${CHILD_C_FLAGS}"
    "-DCMAKE_CXX_FLAGS=${CHILD_CXX_FLAGS}"
)
# Other settings that shape how a program is compiled and linked, when this build has them: the
# MSVC runtime (a /MT library does not link into a /MD program), the macOS architectures, a
# toolchain file and the linker flags. The dependencies are not handed over: each project finds
# them through CMAKE_PREFIX_PATH, the way README tells downstream projects to.
foreach(variable CMAKE_MSVC_RUNTIME_LIBRARY CMAKE_OSX_ARCHITECTURES CMAKE_TOOLCHAIN_FILE
                 CMAKE_EXE_LINKER_FLAGS)
    if(${variable})
        list(APPEND CHILD_CONFIGURE_ARGS "-D${variable}=${${variable}}")
    endif()
endforeach()

# Consumer smoke: configure, build and run a tiny C++20 parent project that defines the
# dependency targets with find_package() and add_subdirectory()s this library. It covers what
# unit tests cannot: the dependency options must not leak into the parent's cache (its
# BUILD_TESTING stays ON), a C++20 consumer must link against the C++17-built library (same
# ByteView type), a parent with its own `tinycbor` target must not clash with the library, and
# the parent's global upstream TinyCBOR macros (CBOR_NO_PARSER_API, CBOR_PARSER_MAX_RECURSIONS=4)
# must not reach the library's private copy (ten nested arrays still parse). Not when
# cross-compiling: the program runs on the build machine.
if(NOT CMAKE_CROSSCOMPILING)
    # Not consumer-build: build trees from before this harness have one, made with the default
    # generator, which CMake refuses to reconfigure with another.
    set(CONSUMER_BUILD_DIR ${CMAKE_CURRENT_BINARY_DIR}/consumer-test)
    add_test(NAME consumer_configure
        COMMAND ${CMAKE_COMMAND}
            -S ${CMAKE_CURRENT_SOURCE_DIR}/consumer
            -B ${CONSUMER_BUILD_DIR}
            ${CHILD_CONFIGURE_ARGS}
            -DCBOR_CODEC_ROOT=${PROJECT_SOURCE_DIR}
            "-DCMAKE_PREFIX_PATH=${CMAKE_PREFIX_PATH}"
    )
    add_test(NAME consumer_build
        COMMAND ${CMAKE_COMMAND} --build ${CONSUMER_BUILD_DIR} --config $<CONFIG>)
    add_test(NAME consumer_run
        COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CONSUMER_BUILD_DIR} -C $<CONFIG>
                --no-tests=error --output-on-failure)
    set_tests_properties(consumer_build PROPERTIES DEPENDS consumer_configure)
    set_tests_properties(consumer_run PROPERTIES DEPENDS consumer_build)
endif()

# Install smoke: install this build into a prefix, then configure, build and run a downstream
# project that only uses find_package(cbor-codec). It checks that the exported target compiles,
# links and runs, that find_dependency() finds tl-expected, and the installed
# layout (tests/install/CMakeLists.txt). One prefix and one downstream build per configuration,
# so a multi-config build never mixes one configuration's files into another's, and both are
# removed first, so files of an earlier run cannot hide a missing install rule. Not when
# cross-compiling: the program runs on the build machine.
if(NOT CMAKE_CROSSCOMPILING)
    set(INSTALL_TEST_DIR ${CMAKE_CURRENT_BINARY_DIR}/install-test/$<IF:$<BOOL:$<CONFIG>>,$<CONFIG>,default>)
    add_test(NAME install_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${INSTALL_TEST_DIR})
    set_tests_properties(install_clean PROPERTIES FIXTURES_SETUP install_test_dir)
    add_test(NAME install_package
        COMMAND ${CMAKE_COMMAND} --install ${PROJECT_BINARY_DIR} --config $<CONFIG>
                --prefix ${INSTALL_TEST_DIR}/prefix)
    add_test(NAME install_consumer_configure
        COMMAND ${CMAKE_COMMAND}
            -S ${CMAKE_CURRENT_SOURCE_DIR}/install
            -B ${INSTALL_TEST_DIR}/build
            ${CHILD_CONFIGURE_ARGS}
            "-DCMAKE_PREFIX_PATH=${INSTALL_TEST_DIR}/prefix;${CMAKE_PREFIX_PATH}"
            -DCBOR_CODEC_INSTALL_PREFIX=${INSTALL_TEST_DIR}/prefix
            -DCBOR_CODEC_EXPECTED_VERSION=${PROJECT_VERSION}
    )
    add_test(NAME install_consumer_build
        COMMAND ${CMAKE_COMMAND} --build ${INSTALL_TEST_DIR}/build --config $<CONFIG>)
    add_test(NAME install_consumer_run
        COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${INSTALL_TEST_DIR}/build -C $<CONFIG>
                --no-tests=error --output-on-failure)
    set_tests_properties(install_package PROPERTIES FIXTURES_REQUIRED install_test_dir)
    set_tests_properties(install_consumer_configure PROPERTIES DEPENDS install_package)
    set_tests_properties(install_consumer_build PROPERTIES DEPENDS install_consumer_configure)
    set_tests_properties(install_consumer_run PROPERTIES DEPENDS install_consumer_build)
endif()

# Missing dependencies are a configure-time error that says what to do. Each test configures a
# project that must fail, and passes when the output has the expected start of the message (CMake
# wraps long messages, so the pattern stays within the first line). The top-level case hides the
# dependency with CMAKE_DISABLE_FIND_PACKAGE_*, so it fails even where it is installed.
function(add_cbor_codec_deps_missing_test TEST_NAME SOURCE_DIR PATTERN)
    add_test(NAME ${TEST_NAME}
        COMMAND ${CMAKE_COMMAND} -S ${SOURCE_DIR} -B ${CMAKE_CURRENT_BINARY_DIR}/${TEST_NAME}
                ${CHILD_CONFIGURE_ARGS} ${ARGN})
    set_tests_properties(${TEST_NAME} PROPERTIES PASS_REGULAR_EXPRESSION "${PATTERN}")
endfunction()
add_cbor_codec_deps_missing_test(deps_missing_top_level ${PROJECT_SOURCE_DIR} "install-deps\\.cmake"
    -DCBOR_CODEC_BUILD_TESTS=OFF -DCMAKE_DISABLE_FIND_PACKAGE_tl-expected=ON)
add_cbor_codec_deps_missing_test(deps_missing_subproject ${CMAKE_CURRENT_SOURCE_DIR}/deps_missing
    "cbor-codec needs tl::expected" -DCBOR_CODEC_ROOT=${PROJECT_SOURCE_DIR})
# secure-buffer alike: hidden at the top level; not defined by a parent that does define
# tl::expected; of another minor version, which the message names. Registered with add_test
# directly: CMAKE_PREFIX_PATH may hold several entries, which the helper's ARGN would split.
add_test(NAME deps_missing_top_level_secure_buffer
    COMMAND ${CMAKE_COMMAND} -S ${PROJECT_SOURCE_DIR}
            -B ${CMAKE_CURRENT_BINARY_DIR}/deps_missing_top_level_secure_buffer
            ${CHILD_CONFIGURE_ARGS} -DCBOR_CODEC_BUILD_TESTS=OFF
            "-DCMAKE_PREFIX_PATH=${CMAKE_PREFIX_PATH}" -DCMAKE_DISABLE_FIND_PACKAGE_secure-buffer=ON)
set_tests_properties(deps_missing_top_level_secure_buffer PROPERTIES
    PASS_REGULAR_EXPRESSION "cbor-codec needs secure-buffer")
add_test(NAME deps_missing_subproject_secure_buffer
    COMMAND ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_SOURCE_DIR}/deps_missing
            -B ${CMAKE_CURRENT_BINARY_DIR}/deps_missing_subproject_secure_buffer
            ${CHILD_CONFIGURE_ARGS} -DCBOR_CODEC_ROOT=${PROJECT_SOURCE_DIR}
            -DDEPS_MISSING_DEFINE_EXPECTED=ON "-DCMAKE_PREFIX_PATH=${CMAKE_PREFIX_PATH}")
set_tests_properties(deps_missing_subproject_secure_buffer PROPERTIES
    PASS_REGULAR_EXPRESSION "cbor-codec needs safeheron::secure-buffer")
# A prefix holding only the version file of a secure-buffer 0.11.0: rejected, and named.
set(WRONG_SECURE_BUFFER ${CMAKE_CURRENT_BINARY_DIR}/secure-buffer-0.11/lib/cmake/secure-buffer)
file(WRITE ${WRONG_SECURE_BUFFER}/secure-bufferConfig.cmake "")
include(CMakePackageConfigHelpers)
write_basic_package_version_file(${WRONG_SECURE_BUFFER}/secure-bufferConfigVersion.cmake
    VERSION 0.11.0 COMPATIBILITY SameMinorVersion ARCH_INDEPENDENT)
add_test(NAME deps_wrong_version_secure_buffer
    COMMAND ${CMAKE_COMMAND} -S ${PROJECT_SOURCE_DIR}
            -B ${CMAKE_CURRENT_BINARY_DIR}/deps_wrong_version_secure_buffer
            ${CHILD_CONFIGURE_ARGS} -DCBOR_CODEC_BUILD_TESTS=OFF
            -DCMAKE_PREFIX_PATH=${CMAKE_CURRENT_BINARY_DIR}/secure-buffer-0.11
            -Dtl-expected_DIR=${tl-expected_DIR})
set_tests_properties(deps_wrong_version_secure_buffer PROPERTIES
    PASS_REGULAR_EXPRESSION "0\\.11\\.0")

# The check and the test of the publishing scripts. They live in an internal directory that the
# public repository does not have, so there these two are not registered.
set(PUBLISH_DIR ${PROJECT_SOURCE_DIR}/publish)
if(IS_DIRECTORY ${PUBLISH_DIR})
    add_test(NAME publish_check
        COMMAND ${CMAKE_COMMAND} -DCHECK_ONLY=ON -P ${PUBLISH_DIR}/export.cmake
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
    add_test(NAME publish_export
        COMMAND ${CMAKE_COMMAND} -DREPO=${PROJECT_SOURCE_DIR}
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/publish-export-test
                -P ${PUBLISH_DIR}/export_test.cmake)
endif()
