// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// decode<T>() and the decode side of the built-in leaf Codecs (USAGE.md §3.1, §5.1 decoding
// table).
#include <gtest/gtest.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <cbor-codec/codec.h>
#include <cbor-codec/decode.h>
#include <cbor-codec/encode.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;
using cbor::detail::has_codec_decode_v;

namespace {

// Decodes T from hex input: "ok", or the error-code name.
template <typename T>
std::string decoded_outcome(const char* input) {
    const auto bytes = hex(input);
    return outcome(cbor::decode<T>(bytes));
}

struct DecodeThrowsBadAlloc {};
struct DecodeThrowsOther {};

}  // namespace

template <> struct cbor::Codec<DecodeThrowsBadAlloc> {
    static Result<DecodeThrowsBadAlloc> decode(ValueView) { throw std::bad_alloc(); }
};
template <> struct cbor::Codec<DecodeThrowsOther> {
    static Result<DecodeThrowsOther> decode(ValueView) { throw std::logic_error("bug"); }
};

static_assert(has_codec_decode_v<bool>);
static_assert(has_codec_decode_v<uint8_t> && has_codec_decode_v<int64_t> && has_codec_decode_v<std::size_t>);
static_assert(has_codec_decode_v<std::string>);
static_assert(has_codec_decode_v<std::vector<uint8_t>> && has_codec_decode_v<std::vector<std::byte>>);
static_assert(has_codec_decode_v<std::array<uint8_t, 4>> && has_codec_decode_v<std::array<std::byte, 4>>);
// Encode-only types: a view or pointer cannot own the decoded data.
static_assert(!has_codec_decode_v<std::string_view>);
static_assert(!has_codec_decode_v<cbor::ByteView>);
static_assert(!has_codec_decode_v<const char*>);
static_assert(!has_codec_decode_v<char[4]>);
static_assert(!has_codec_decode_v<char> && !has_codec_decode_v<double>);
#if defined(__cpp_char8_t)   // C++20, when the tests are built with CBOR_CODEC_TEST_CXX_STANDARD=20
static_assert(!has_codec_decode_v<char8_t>);
#endif

TEST(Decode, UnsignedTargetsCheckTheirRange) {
    EXPECT_EQ(cbor::decode<uint8_t>(hex("18 ff")).value_or(0), 255);
    EXPECT_EQ(decoded_outcome<uint8_t>("19 01 00"), "integer_overflow");   // 256 does not fit
    EXPECT_EQ(cbor::decode<uint16_t>(hex("19 ff ff")).value_or(0), 65535);
    EXPECT_EQ(decoded_outcome<uint16_t>("1a 00 01 00 00"), "integer_overflow");
    EXPECT_EQ(cbor::decode<uint64_t>(hex("1b ff ff ff ff ff ff ff ff")).value_or(0),
              std::numeric_limits<uint64_t>::max());
    EXPECT_EQ(decoded_outcome<uint32_t>("1b 00 00 00 01 00 00 00 00"), "integer_overflow");
}

TEST(Decode, ANegativeIntegerIsNotUnsigned) {
    auto r = cbor::decode<uint64_t>(hex("20"));
    ASSERT_EQ(outcome(r), "type_mismatch");
    EXPECT_EQ(r.error().expected, cbor::ItemType::unsigned_int);
    EXPECT_EQ(r.error().actual, cbor::ItemType::negative_int);
}

TEST(Decode, SignedTargetsCheckTheirRange) {
    EXPECT_EQ(cbor::decode<int8_t>(hex("38 7f")).value_or(0), -128);
    EXPECT_EQ(decoded_outcome<int8_t>("38 80"), "integer_overflow");   // -129
    EXPECT_EQ(cbor::decode<int8_t>(hex("18 7f")).value_or(0), 127);
    EXPECT_EQ(decoded_outcome<int8_t>("18 80"), "integer_overflow");   // 128
    EXPECT_EQ(cbor::decode<int64_t>(hex("3b 7f ff ff ff ff ff ff ff")).value_or(0),
              std::numeric_limits<int64_t>::min());
    EXPECT_EQ(decoded_outcome<int64_t>("1b 80 00 00 00 00 00 00 00"), "integer_overflow");   // 2^63
    EXPECT_EQ(decoded_outcome<int64_t>("3b ff ff ff ff ff ff ff ff"), "integer_overflow");   // -2^64
}

TEST(Decode, OverflowReportsTheItemOffset) {
    const auto bytes = hex("19 01 00");
    auto r = cbor::decode<uint8_t>(bytes);
    ASSERT_EQ(outcome(r), "integer_overflow");
    EXPECT_EQ(r.error().offset, 0u);
}

TEST(Decode, NoCrossTypeConversion) {
    auto text_as_int = cbor::decode<int>(hex("61 31"));
    ASSERT_EQ(outcome(text_as_int), "type_mismatch");
    EXPECT_EQ(text_as_int.error().expected, cbor::ItemType::integer);
    EXPECT_EQ(text_as_int.error().actual, cbor::ItemType::text_string);
    EXPECT_EQ(decoded_outcome<bool>("01"), "type_mismatch");                    // 1 is not true
    EXPECT_EQ(decoded_outcome<int>("f5"), "type_mismatch");                     // true is not 1
    EXPECT_EQ(decoded_outcome<std::string>("41 61"), "type_mismatch");          // bytes are not text
    EXPECT_EQ(decoded_outcome<std::vector<uint8_t>>("61 61"), "type_mismatch"); // text is not bytes
    EXPECT_EQ(decoded_outcome<std::string>("f6"), "type_mismatch");             // null is not text
    EXPECT_EQ(decoded_outcome<uint8_t>("f9 3c 00"), "type_mismatch");           // no floats in v1
}

TEST(Decode, Bool) {
    EXPECT_EQ(cbor::decode<bool>(hex("f5")).value_or(false), true);
    EXPECT_EQ(cbor::decode<bool>(hex("f4")).value_or(true), false);
}

TEST(Decode, TextOwnsItsCopy) {
    std::vector<uint8_t> input = hex("65 61 6c 69 63 65");
    auto r = cbor::decode<std::string>(input);
    ASSERT_EQ(outcome(r), "ok");
    input[1] = 'X';   // the decoded string does not point into the input
    EXPECT_EQ(*r, "alice");
    EXPECT_EQ(cbor::decode<std::string>(hex("60")).value_or("x"), "");
}

TEST(Decode, Bytes) {
    auto v = cbor::decode<std::vector<uint8_t>>(hex("43 01 02 03"));
    ASSERT_EQ(outcome(v), "ok");
    EXPECT_EQ(to_hex(*v), "01 02 03");

    auto b = cbor::decode<std::vector<std::byte>>(hex("42 0a 0b"));
    ASSERT_EQ(outcome(b), "ok");
    ASSERT_EQ(b->size(), 2u);
    EXPECT_EQ((*b)[1], std::byte{0x0b});

    auto a = cbor::decode<std::array<uint8_t, 2>>(hex("42 aa bb"));
    ASSERT_EQ(outcome(a), "ok");
    EXPECT_EQ((*a)[0], 0xaa);
    EXPECT_EQ((decoded_outcome<std::array<uint8_t, 3>>("42 aa bb")), "length_mismatch");
    EXPECT_EQ((decoded_outcome<std::array<std::byte, 1>>("42 aa bb")), "length_mismatch");

    auto empty = cbor::decode<std::vector<uint8_t>>(hex("40"));
    ASSERT_EQ(outcome(empty), "ok");
    EXPECT_TRUE(empty->empty());
}

TEST(Decode, AChunkedStringIsUnsupported) {
    EXPECT_EQ(decoded_outcome<std::vector<uint8_t>>("5f 41 01 41 02 ff"), "unsupported_indefinite_length");
    EXPECT_EQ(decoded_outcome<std::string>("7f 61 61 ff"), "unsupported_indefinite_length");
}

TEST(Decode, ByteViewEntryValidatesTheWholeInput) {
    EXPECT_EQ(outcome(cbor::decode<uint8_t>(cbor::ByteView(static_cast<const uint8_t*>(nullptr), 4))), "invalid_view");   // null, size 4
    EXPECT_EQ(decoded_outcome<uint8_t>("01 02"), "trailing_data");
    EXPECT_EQ(outcome(cbor::decode<uint8_t>(cbor::ByteView{})), "truncated");
    EXPECT_EQ(decoded_outcome<std::string>("62 ff fe"), "invalid_utf8");
}

TEST(Decode, FromAnExistingView) {
    const auto bytes = hex("82 01 63 61 62 63");   // [1, "abc"]
    auto root = cbor::parse(bytes);
    ASSERT_EQ(outcome(root), "ok");
    auto array = root->as_array();
    ASSERT_EQ(outcome(array), "ok");
    auto it = array->begin();
    ++it;
    auto text = cbor::decode<std::string>(*it);
    ASSERT_EQ(outcome(text), "ok");
    EXPECT_EQ(*text, "abc");
}

TEST(Decode, RoundTrips) {
    const auto through = [](auto value) {
        using T = decltype(value);
        auto bytes = cbor::encode(value);
        EXPECT_EQ(outcome(bytes), "ok");
        auto back = cbor::decode<T>(*bytes);
        EXPECT_EQ(outcome(back), "ok");
        return back && *back == value;
    };
    EXPECT_TRUE(through(true));
    EXPECT_TRUE(through(uint8_t{200}));
    EXPECT_TRUE(through(int16_t{-300}));
    EXPECT_TRUE(through(std::numeric_limits<int64_t>::min()));
    EXPECT_TRUE(through(std::numeric_limits<uint64_t>::max()));
    EXPECT_TRUE(through(std::string("h\xc3\xa9llo")));
    EXPECT_TRUE(through(std::vector<uint8_t>{0, 255}));
    EXPECT_TRUE(through(std::array<uint8_t, 3>{1, 2, 3}));
}

TEST(Decode, BadAllocBecomesOutOfMemory) {
    EXPECT_EQ(decoded_outcome<DecodeThrowsBadAlloc>("00"), "out_of_memory");
}

TEST(Decode, OtherExceptionsPropagate) {
    const auto bytes = hex("00");
    EXPECT_THROW((void)cbor::decode<DecodeThrowsOther>(bytes), std::logic_error);
}
