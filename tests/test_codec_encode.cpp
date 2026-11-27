// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Built-in Codecs for leaf types, encode side (USAGE.md §5.1 encoding table).
#include <gtest/gtest.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <cbor-codec/codec.h>
#include <cbor-codec/encoder.h>
#include <cbor-codec/parse.h>
#include <cbor-codec/try.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;
using cbor::detail::has_codec_encode_v;

namespace {

// An allocator other than std::allocator, standing in for SecureBytes' SecureAllocator.
template <typename T>
struct OtherAllocator : std::allocator<T> {
    template <typename U>
    struct rebind { using other = OtherAllocator<U>; };
    OtherAllocator() = default;
    template <typename U>
    OtherAllocator(const OtherAllocator<U>&) {}
};

// Encodes `value` as the one top-level item: its bytes as hex, or "error: <code>".
template <typename T>
std::string encoded(const T& value) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    if (auto r = enc.encode(value); !r) return "error: " + outcome(r);
    auto n = enc.finish();
    if (!n) return "error: " + outcome(n);
    EXPECT_TRUE(cbor::parse(out).has_value()) << to_hex(out);
    return to_hex(out);
}

}  // namespace

#if defined(__SIZEOF_INT128__)
// Wider than CBOR's 64-bit integers; in GNU mode is_integral is true for these.
static_assert(!has_codec_encode_v<__int128> && !has_codec_encode_v<unsigned __int128>);
#endif
static_assert(has_codec_encode_v<bool>);
static_assert(has_codec_encode_v<int8_t> && has_codec_encode_v<uint8_t>);
static_assert(has_codec_encode_v<int16_t> && has_codec_encode_v<uint16_t>);
static_assert(has_codec_encode_v<int32_t> && has_codec_encode_v<uint32_t>);
static_assert(has_codec_encode_v<int64_t> && has_codec_encode_v<uint64_t>);
static_assert(has_codec_encode_v<int> && has_codec_encode_v<long> && has_codec_encode_v<long long>);
static_assert(has_codec_encode_v<std::size_t> && has_codec_encode_v<unsigned long long>);
static_assert(has_codec_encode_v<std::string> && has_codec_encode_v<std::string_view>);
static_assert(has_codec_encode_v<const char*> && has_codec_encode_v<char[6]>);
static_assert(has_codec_encode_v<std::vector<uint8_t>> && has_codec_encode_v<std::vector<std::byte>>);
static_assert(has_codec_encode_v<std::vector<uint8_t, OtherAllocator<uint8_t>>>);
static_assert(has_codec_encode_v<std::array<uint8_t, 4>> && has_codec_encode_v<std::array<std::byte, 0>>);
static_assert(has_codec_encode_v<cbor::ByteView>);
// Characters are text units, not numbers; floats are out of v1; containers of non-byte elements
// come with the typed layer.
static_assert(!has_codec_encode_v<char> && !has_codec_encode_v<wchar_t>);
static_assert(!has_codec_encode_v<char16_t> && !has_codec_encode_v<char32_t>);
#if defined(__cpp_char8_t)   // C++20, when the tests are built with CBOR_CODEC_TEST_CXX_STANDARD=20
static_assert(!has_codec_encode_v<char8_t>);
#endif
static_assert(!has_codec_encode_v<float> && !has_codec_encode_v<double>);
static_assert(!has_codec_encode_v<std::vector<char>>);
static_assert(!has_codec_encode_v<char*>);
static_assert(!has_codec_encode_v<cbor::MutableByteView>);   // an output target, not a field type

TEST(CodecEncode, Integers) {
    EXPECT_EQ(encoded(int8_t{-128}), "38 7f");
    EXPECT_EQ(encoded(uint8_t{255}), "18 ff");
    EXPECT_EQ(encoded(int16_t{-1000}), "39 03 e7");
    EXPECT_EQ(encoded(uint16_t{1000}), "19 03 e8");
    EXPECT_EQ(encoded(int{-1}), "20");
    EXPECT_EQ(encoded(std::size_t{24}), "18 18");
    EXPECT_EQ(encoded(std::numeric_limits<int64_t>::min()), "3b 7f ff ff ff ff ff ff ff");
    EXPECT_EQ(encoded(std::numeric_limits<uint64_t>::max()), "1b ff ff ff ff ff ff ff ff");
}

TEST(CodecEncode, Bool) {
    EXPECT_EQ(encoded(true), "f5");
    EXPECT_EQ(encoded(false), "f4");
}

TEST(CodecEncode, Text) {
    EXPECT_EQ(encoded(std::string("alice")), "65 61 6c 69 63 65");
    EXPECT_EQ(encoded(std::string_view("hi")), "62 68 69");
    const char* p = "hi";
    EXPECT_EQ(encoded(p), "62 68 69");
    EXPECT_EQ(encoded("alice"), "65 61 6c 69 63 65");   // a string literal: char[6]
    const char embedded[] = "a\0b";                     // stops at the first NUL
    EXPECT_EQ(encoded(embedded), "61 61");
    const char unterminated[3] = {'x', 'y', 'z'};       // never reads past the array
    EXPECT_EQ(encoded(unterminated), "63 78 79 7a");
}

TEST(CodecEncode, TextErrors) {
    const char* null_text = nullptr;
    EXPECT_EQ(encoded(null_text), "error: invalid_value");
    EXPECT_EQ(encoded(std::string("\xc3\x28", 2)), "error: invalid_utf8");
}

TEST(CodecEncode, Bytes) {
    EXPECT_EQ(encoded(std::vector<uint8_t>{1, 2, 3}), "43 01 02 03");
    EXPECT_EQ(encoded(std::vector<std::byte>{std::byte{9}}), "41 09");
    EXPECT_EQ(encoded(std::vector<uint8_t, OtherAllocator<uint8_t>>{7}), "41 07");
    EXPECT_EQ(encoded(std::array<uint8_t, 2>{0xaa, 0xbb}), "42 aa bb");
    EXPECT_EQ(encoded(std::array<std::byte, 0>{}), "40");
    const std::vector<uint8_t> raw = {5, 6};
    EXPECT_EQ(encoded(cbor::ByteView(raw.data(), raw.size())), "42 05 06");
    EXPECT_EQ(encoded(std::vector<uint8_t>{}), "40");
}

// USAGE.md §4.4 "Basic Use", with the built-in mappings.
TEST(CodecEncode, UsageBasicExamples) {
    std::vector<uint8_t> out;
    const std::vector<uint8_t> pubkey = {1, 2, 3};
    auto map_example = [&]() -> cbor::Result<std::size_t> {
        cbor::Encoder enc(out);
        auto map = enc.start_map(2);
        if (!map) return cbor::unexpected(map.error());
        CBOR_TRY(map->entry(1, "alice"));
        CBOR_TRY(map->entry(2, pubkey));
        CBOR_TRY(map->end());
        return enc.finish();
    };
    auto n = map_example();
    ASSERT_EQ(outcome(n), "ok");
    EXPECT_EQ(*n, out.size());
    EXPECT_EQ(to_hex(out), "a2 01 65 61 6c 69 63 65 02 43 01 02 03");

    std::vector<uint8_t> out2;
    auto array_example = [&]() -> cbor::Result<void> {
        cbor::Encoder enc2(out2);
        auto array = enc2.start_array(2);
        if (!array) return cbor::unexpected(array.error());
        CBOR_TRY(array->add(123));
        CBOR_TRY(array->add("alice"));
        CBOR_TRY(array->end());
        CBOR_TRY(enc2.finish());
        return {};
    };
    ASSERT_EQ(outcome(array_example()), "ok");
    EXPECT_EQ(to_hex(out2), "82 18 7b 65 61 6c 69 63 65");
}

// USAGE.md §4.4 "Nested Containers", with the built-in mappings.
TEST(CodecEncode, UsageNestedExample) {
    std::vector<uint8_t> out;
    auto nested = [&]() -> cbor::Result<void> {
        cbor::Encoder enc(out);
        CBOR_TRY_ASSIGN(root, enc.start_map(3));
        CBOR_TRY(root.entry(1, "alice"));

        CBOR_TRY_ASSIGN(values, root.start_array(2, 2));
        CBOR_TRY(values.add(100));
        CBOR_TRY(values.add(200));
        CBOR_TRY(values.end());

        CBOR_TRY_ASSIGN(options, root.start_map(3, 1));
        CBOR_TRY(options.entry("enabled", true));
        CBOR_TRY(options.end());

        CBOR_TRY(root.end());
        CBOR_TRY(enc.finish());
        return {};
    };
    ASSERT_EQ(outcome(nested()), "ok");
    EXPECT_EQ(to_hex(out), "a3 01 65 61 6c 69 63 65 02 82 18 64 18 c8 03 a1 67 65 6e 61 62 6c 65 64 f5");
    EXPECT_TRUE(cbor::parse(out).has_value());
}
