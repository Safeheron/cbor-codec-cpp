// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <cbor-codec/parse.h>
#include "hex.h"

namespace cbor = safeheron::cbor;

TEST(Scalars, UnsignedWidths) {
    struct Case { const char* hex; uint64_t v; };
    const Case cases[] = {
        {"00", 0}, {"17", 23}, {"18 18", 24}, {"18 ff", 255}, {"19 01 00", 256},
        {"1a 00 01 00 00", 65536}, {"1b 00 00 00 01 00 00 00 00", 4294967296ull},
        {"1b ff ff ff ff ff ff ff ff", 18446744073709551615ull},
    };
    for (const auto& c : cases) {
        auto in = hex(c.hex);
        auto r = cbor::parse(in)->as_uint();
        ASSERT_TRUE(r.has_value()) << c.hex;
        EXPECT_EQ(*r, c.v) << c.hex;
    }
}

TEST(Scalars, AsIntAcceptsBothSignsWithinRange) {
    auto pos = hex("18 2a");
    EXPECT_EQ(*cbor::parse(pos)->as_int(), 42);
    auto neg = hex("20");
    EXPECT_EQ(*cbor::parse(neg)->as_int(), -1);
    auto min = hex("3b 7f ff ff ff ff ff ff ff");   // -2^63
    EXPECT_EQ(*cbor::parse(min)->as_int(), INT64_MIN);
    auto max = hex("1b 7f ff ff ff ff ff ff ff");   // 2^63 - 1
    EXPECT_EQ(*cbor::parse(max)->as_int(), INT64_MAX);
}

TEST(Scalars, AsIntOverflow) {
    auto big = hex("1b 80 00 00 00 00 00 00 00");   // 2^63
    auto r = cbor::parse(big)->as_int();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::integer_overflow);
    EXPECT_EQ(r.error().offset, 0u);
    EXPECT_TRUE(cbor::parse(big)->as_uint().has_value());   // as_uint is fine with it

    auto lowest = hex("3b 80 00 00 00 00 00 00 00");   // -2^63 - 1
    auto r2 = cbor::parse(lowest)->as_int();
    ASSERT_FALSE(r2.has_value());
    EXPECT_EQ(r2.error().code, cbor::ErrorCode::integer_overflow);
}

TEST(Scalars, AsUintOnNegativeIsTypeMismatch) {
    auto neg = hex("20");
    auto r = cbor::parse(neg)->as_uint();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(r.error().expected, cbor::ItemType::unsigned_int);
    EXPECT_EQ(r.error().actual, cbor::ItemType::negative_int);
}

TEST(Scalars, NoCrossTypeConversion) {
    auto text = hex("61 61");
    auto r = cbor::parse(text)->as_int();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(r.error().expected, cbor::ItemType::integer);
    EXPECT_EQ(r.error().actual, cbor::ItemType::text_string);

    auto t = hex("f5");
    auto b = cbor::parse(t)->as_bool();
    ASSERT_TRUE(b.has_value());
    EXPECT_TRUE(*b);
    auto f = hex("f4");
    EXPECT_FALSE(*cbor::parse(f)->as_bool());

    auto one = hex("01");
    auto nb = cbor::parse(one)->as_bool();   // integer 1 is not a bool
    ASSERT_FALSE(nb.has_value());
    EXPECT_EQ(nb.error().code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(nb.error().expected, cbor::ItemType::boolean);
    EXPECT_EQ(nb.error().actual, cbor::ItemType::unsigned_int);
}
