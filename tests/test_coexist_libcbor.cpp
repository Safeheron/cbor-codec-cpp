// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The library shares a program and this translation unit with the real libcbor (USAGE.md §8.3):
// libcbor's <cbor.h> and the library's headers together, libcbor's cbor_encode_uint and
// cbor_encode_null (TinyCBOR has functions of the same names), and each library reading what the
// other wrote.
#include <gtest/gtest.h>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include <cbor.h>
#include <cbor-codec/cbor.h>

namespace cbor = safeheron::cbor;

TEST(CoexistLibcbor, LibcborWorks) {
    unsigned char buf[9];
    ASSERT_EQ(cbor_encode_uint(42, buf, sizeof buf), 2u);
    EXPECT_EQ(buf[0], 0x18);
    EXPECT_EQ(buf[1], 0x2a);
    ASSERT_EQ(cbor_encode_null(buf, sizeof buf), 1u);
    EXPECT_EQ(buf[0], 0xf6);

    cbor_item_t* item = cbor_build_uint8(42);
    unsigned char* out = nullptr;
    size_t capacity = 0;
    const size_t n = cbor_serialize_alloc(item, &out, &capacity);   // uses cbor_encode_uint inside
    cbor_decref(&item);
    ASSERT_EQ(n, 2u);
    const std::vector<std::uint8_t> bytes(out, out + n);
    std::free(out);
    EXPECT_EQ(bytes, (std::vector<std::uint8_t>{0x18, 0x2a}));
}

TEST(CoexistLibcbor, EachReadsWhatTheOtherWrote) {
    // libcbor writes, this library reads.
    cbor_item_t* item = cbor_build_uint8(7);
    unsigned char* out = nullptr;
    size_t capacity = 0;
    const size_t n = cbor_serialize_alloc(item, &out, &capacity);
    cbor_decref(&item);
    ASSERT_GT(n, 0u);
    const std::vector<std::uint8_t> from_libcbor(out, out + n);
    std::free(out);
    auto decoded = cbor::decode<unsigned>(from_libcbor);
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(*decoded, 7u);

    // This library writes [[1], [2, 3]], libcbor reads.
    auto ours = cbor::encode<std::vector<std::uint8_t>>(std::vector<std::vector<int>>{{1}, {2, 3}});
    ASSERT_TRUE(ours.has_value());
    cbor_load_result result;
    cbor_item_t* loaded = cbor_load(ours->data(), ours->size(), &result);
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(result.error.code, CBOR_ERR_NONE);
    EXPECT_TRUE(cbor_isa_array(loaded));
    EXPECT_EQ(cbor_array_size(loaded), 2u);
    cbor_decref(&loaded);
}
