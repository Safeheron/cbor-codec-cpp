// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <cbor-codec/parse.h>
#include "hex.h"

namespace cbor = safeheron::cbor;

TEST(Tags, TagNumberAndTaggedValue) {
    auto in = hex("c1 1a 55 4b bf d3");   // 1(1431027667)
    auto v = *cbor::parse(in);
    ASSERT_EQ(v.type(), cbor::ItemType::tag);
    EXPECT_EQ(*v.tag(), 1u);
    auto inner = v.tagged_value();
    ASSERT_TRUE(inner.has_value());
    EXPECT_EQ(inner->type(), cbor::ItemType::unsigned_int);
    EXPECT_EQ(*inner->as_uint(), 1431027667u);
    EXPECT_EQ(inner->offset(), 1u);
    EXPECT_EQ(v.offset(), 0u);   // the outer view did not move
}

TEST(Tags, TypeDoesNotSeeThroughTags) {
    auto in = hex("c1 05");
    auto v = *cbor::parse(in);
    auto r = v.as_uint();   // the item is a tag, not an integer
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(r.error().expected, cbor::ItemType::unsigned_int);
    EXPECT_EQ(r.error().actual, cbor::ItemType::tag);
}

TEST(Tags, NestedTagsPeelOneLevelAtATime) {
    auto in = hex("c1 c1 05");   // 1(1(5))
    auto v = *cbor::parse(in);
    EXPECT_EQ(*v.tag(), 1u);
    auto l1 = *v.tagged_value();
    ASSERT_EQ(l1.type(), cbor::ItemType::tag);
    EXPECT_EQ(l1.offset(), 1u);
    auto l2 = *l1.tagged_value();
    EXPECT_EQ(l2.type(), cbor::ItemType::unsigned_int);
    EXPECT_EQ(*l2.as_uint(), 5u);
    EXPECT_EQ(l2.offset(), 2u);
}

TEST(Tags, LargeTagNumber) {
    auto in = hex("d9 d9 f7 01");   // 55799(1), the CBOR self-describe tag
    auto v = *cbor::parse(in);
    EXPECT_EQ(*v.tag(), 55799u);
    EXPECT_EQ(*v.tagged_value()->as_uint(), 1u);
}

TEST(Tags, TagOnNonTagIsTypeMismatch) {
    auto in = hex("05");
    auto v = *cbor::parse(in);
    auto r = v.tag();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(r.error().expected, cbor::ItemType::tag);
    EXPECT_EQ(r.error().actual, cbor::ItemType::unsigned_int);
    EXPECT_FALSE(v.tagged_value().has_value());
}
