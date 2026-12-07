// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

// The library's version, written here and nowhere else: CMake reads these three lines
// (cmake/version.cmake), and so does the check of release tags. Each one stands alone, starts
// with #define at the beginning of the line, and holds a decimal number: 0, or digits not
// starting with 0 (no suffix, no parentheses, no comment after it).
#define CBOR_CODEC_VERSION_MAJOR 0
#define CBOR_CODEC_VERSION_MINOR 3
#define CBOR_CODEC_VERSION_PATCH 1

#define CBOR_CODEC_DETAIL_STRINGIFY_IMPL(x) #x
#define CBOR_CODEC_DETAIL_STRINGIFY(x) CBOR_CODEC_DETAIL_STRINGIFY_IMPL(x)

// "MAJOR.MINOR.PATCH": the version of the headers a translation unit is compiled with.
#define CBOR_CODEC_VERSION_STRING                             \
    CBOR_CODEC_DETAIL_STRINGIFY(CBOR_CODEC_VERSION_MAJOR) "." \
    CBOR_CODEC_DETAIL_STRINGIFY(CBOR_CODEC_VERSION_MINOR) "." \
    CBOR_CODEC_DETAIL_STRINGIFY(CBOR_CODEC_VERSION_PATCH)

namespace safeheron::cbor {

// The version of the library linked in, as "MAJOR.MINOR.PATCH". It differs from
// CBOR_CODEC_VERSION_STRING only when the headers and the library come from different versions.
const char* version() noexcept;

}  // namespace safeheron::cbor
