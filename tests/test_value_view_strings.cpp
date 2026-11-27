// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <cbor-codec/parse.h>
#include "hex.h"

namespace cbor = safeheron::cbor;

TEST(Strings, TextViewPointsIntoInput) {
    auto in = hex("65 61 6c 69 63 65");   // "alice"
    auto v = *cbor::parse(in);
    auto s = v.as_text_view();
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(*s, "alice");
    EXPECT_EQ(reinterpret_cast<const uint8_t*>(s->data()), in.data() + 1);   // zero-copy
}

TEST(Strings, BytesViewPointsIntoInput) {
    auto in = hex("43 01 02 03");
    auto b = cbor::parse(in)->as_bytes_view();
    ASSERT_TRUE(b.has_value());
    ASSERT_EQ(b->size(), 3u);
    EXPECT_EQ(b->data(), in.data() + 1);
    EXPECT_EQ(b->data()[2], 3);
}

TEST(Strings, EmptyStringsAreValidViews) {
    auto t = hex("60");
    auto s = cbor::parse(t)->as_text_view();
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->size(), 0u);

    auto b = hex("40");
    auto bv = cbor::parse(b)->as_bytes_view();
    ASSERT_TRUE(bv.has_value());
    EXPECT_EQ(bv->size(), 0u);
}

TEST(Strings, LongStringUsesMultiByteLength) {
    std::vector<uint8_t> in = {0x58, 0x20};   // byte string of 32
    for (int i = 0; i < 32; ++i) in.push_back(static_cast<uint8_t>(i));
    auto bv = cbor::parse(in)->as_bytes_view();
    ASSERT_TRUE(bv.has_value());
    EXPECT_EQ(bv->size(), 32u);
    EXPECT_EQ(bv->data(), in.data() + 2);
    EXPECT_EQ(bv->data()[31], 31);
}

TEST(Strings, TextAndBytesAreStrictlySeparate) {
    auto text = hex("61 61");
    auto r1 = cbor::parse(text)->as_bytes_view();
    ASSERT_FALSE(r1.has_value());
    EXPECT_EQ(r1.error().code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(r1.error().expected, cbor::ItemType::byte_string);
    EXPECT_EQ(r1.error().actual, cbor::ItemType::text_string);

    auto bytes = hex("41 61");
    auto r2 = cbor::parse(bytes)->as_text_view();
    ASSERT_FALSE(r2.has_value());
    EXPECT_EQ(r2.error().expected, cbor::ItemType::text_string);
    EXPECT_EQ(r2.error().actual, cbor::ItemType::byte_string);
}
