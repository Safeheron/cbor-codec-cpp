// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The version is written once, as the three numbers in <cbor-codec/version.h>. The string, the
// library's version() and CMake's PROJECT_VERSION all come from them and must agree.
#include <gtest/gtest.h>
#include <string>
#include <cbor-codec/version.h>

// The numbers work in the preprocessor, which is what they are for.
#if !(CBOR_CODEC_VERSION_MAJOR >= 0 && CBOR_CODEC_VERSION_MINOR >= 0 && \
      CBOR_CODEC_VERSION_PATCH >= 0)
#error "the version macros must be integer literals"
#endif

TEST(Version, StringIsTheThreeNumbers) {
    EXPECT_EQ(std::string(CBOR_CODEC_VERSION_STRING),
              std::to_string(CBOR_CODEC_VERSION_MAJOR) + "." +
                  std::to_string(CBOR_CODEC_VERSION_MINOR) + "." +
                  std::to_string(CBOR_CODEC_VERSION_PATCH));
}

// The library linked in was built from these headers.
TEST(Version, LibraryMatchesHeaders) {
    EXPECT_STREQ(safeheron::cbor::version(), CBOR_CODEC_VERSION_STRING);
}

// CMake read the same version: CBOR_CODEC_EXPECTED_VERSION is PROJECT_VERSION.
TEST(Version, MatchesCMake) {
    EXPECT_STREQ(CBOR_CODEC_VERSION_STRING, CBOR_CODEC_EXPECTED_VERSION);
}
