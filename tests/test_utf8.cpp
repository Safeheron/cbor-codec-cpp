// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// detail::is_valid_utf8 must accept exactly what parse() accepts in a text string, or the library
// could write text its own parse() rejects, or refuse text it would read.
#include <gtest/gtest.h>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>
#include <cbor-codec/detail/utf8.h>
#include <cbor-codec/parse.h>

namespace cbor = safeheron::cbor;
using cbor::detail::is_valid_utf8;

static std::string bytes(std::initializer_list<int> list) {
    std::string s;
    for (int b : list) s.push_back(static_cast<char>(b));
    return s;
}

TEST(Utf8, Accepts) {
    EXPECT_TRUE(is_valid_utf8(""));
    EXPECT_TRUE(is_valid_utf8("alice"));
    EXPECT_TRUE(is_valid_utf8(std::string("a\0b", 3)));            // NUL is a code point
    EXPECT_TRUE(is_valid_utf8(bytes({0xc3, 0xa9})));               // U+00E9
    EXPECT_TRUE(is_valid_utf8(bytes({0xe2, 0x82, 0xac})));         // U+20AC
    EXPECT_TRUE(is_valid_utf8(bytes({0xed, 0x9f, 0xbf})));         // U+D7FF, below the surrogates
    EXPECT_TRUE(is_valid_utf8(bytes({0xee, 0x80, 0x80})));         // U+E000, above them
    EXPECT_TRUE(is_valid_utf8(bytes({0xf0, 0x9f, 0x98, 0x80})));   // U+1F600
    EXPECT_TRUE(is_valid_utf8(bytes({0xf4, 0x8f, 0xbf, 0xbf})));   // U+10FFFF
}

TEST(Utf8, Rejects) {
    EXPECT_FALSE(is_valid_utf8(bytes({0x80})));                    // lone continuation byte
    EXPECT_FALSE(is_valid_utf8(bytes({0xc0, 0x80})));              // overlong NUL
    EXPECT_FALSE(is_valid_utf8(bytes({0xc1, 0xbf})));              // overlong 2-byte
    EXPECT_FALSE(is_valid_utf8(bytes({0xe0, 0x80, 0x80})));        // overlong 3-byte
    EXPECT_FALSE(is_valid_utf8(bytes({0xf0, 0x80, 0x80, 0x80})));  // overlong 4-byte
    EXPECT_FALSE(is_valid_utf8(bytes({0xed, 0xa0, 0x80})));        // U+D800
    EXPECT_FALSE(is_valid_utf8(bytes({0xed, 0xbf, 0xbf})));        // U+DFFF
    EXPECT_FALSE(is_valid_utf8(bytes({0xf4, 0x90, 0x80, 0x80})));  // U+110000
    EXPECT_FALSE(is_valid_utf8(bytes({0xf5, 0x80, 0x80, 0x80})));  // lead byte above F4
    EXPECT_FALSE(is_valid_utf8(bytes({0xff})));
    EXPECT_FALSE(is_valid_utf8(bytes({0xc3})));                    // truncated 2-byte
    EXPECT_FALSE(is_valid_utf8(bytes({0xe2, 0x82})));              // truncated 3-byte
    EXPECT_FALSE(is_valid_utf8(bytes({0xc3, 0x41})));              // bad continuation byte
    EXPECT_FALSE(is_valid_utf8(bytes({0x61, 0xe2, 0x28, 0xa1})));  // bad sequence after ASCII
}

// Wraps `text` (fewer than 24 bytes) in a CBOR text-string header and asks parse().
static bool parse_accepts(const std::string& text) {
    std::vector<uint8_t> item;
    item.push_back(static_cast<uint8_t>(0x60 + text.size()));
    item.insert(item.end(), text.begin(), text.end());
    return cbor::parse(item).has_value();
}

// Every 1-byte string, and every 2-byte string whose first byte is a multi-byte lead or invalid
// (0xc0..0xff): the ASCII-led ones add nothing. Kept small so the sanitizer build stays quick.
TEST(Utf8, AgreesWithParseOnShortStrings) {
    for (int a = 0; a < 256; ++a) {
        ASSERT_EQ(is_valid_utf8(bytes({a})), parse_accepts(bytes({a}))) << a;
    }
    for (int a = 0xc0; a < 256; ++a) {
        for (int b = 0; b < 256; ++b) {
            const std::string s = bytes({a, b});
            ASSERT_EQ(is_valid_utf8(s), parse_accepts(s)) << a << ' ' << b;
        }
    }
}

TEST(Utf8, AgreesWithParseOnPseudoRandomThreeAndFourByteStrings) {
    std::uint32_t state = 12345;
    const auto next = [&state] {
        state = state * 1103515245u + 12345u;
        return static_cast<int>((state >> 16) & 0xff);
    };
    // Half of the trailing bytes are forced into the continuation range, so valid sequences occur.
    const auto trail = [&next] { return (next() & 1) ? (0x80 | (next() & 0x3f)) : next(); };
    for (int i = 0; i < 10000; ++i) {
        const std::string s = (i % 2) ? bytes({0xe0 | (next() & 0x0f), trail(), trail()})
                                      : bytes({0xf0 | (next() & 0x0f), trail(), trail(), trail()});
        ASSERT_EQ(is_valid_utf8(s), parse_accepts(s)) << i;
    }
}
