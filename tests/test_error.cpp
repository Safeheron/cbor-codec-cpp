// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <type_traits>
#include <cbor-codec/error.h>

namespace cbor = safeheron::cbor;

static_assert(std::is_aggregate_v<cbor::Error>);
static_assert(std::is_nothrow_copy_constructible_v<cbor::Error>);
static_assert(sizeof(cbor::Error) <= 192, "Error must stay a small, allocation-free value");

TEST(Error, AggregateInitFromCodeAndOffset) {
    cbor::Error e{cbor::ErrorCode::type_mismatch, 15};
    EXPECT_EQ(e.code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(e.offset, 15u);
    EXPECT_EQ(e.expected, cbor::ItemType::unknown);
    EXPECT_EQ(e.actual, cbor::ItemType::unknown);
    EXPECT_EQ(e.path.size, 0u);
    EXPECT_FALSE(e.path_truncated);
    EXPECT_EQ(e.native, 0);
}

TEST(Error, ResultCarriesError) {
    cbor::Result<int> r = cbor::fail(cbor::ErrorCode::invalid_value, 7);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::invalid_value);
    EXPECT_EQ(r.error().offset, 7u);

    cbor::Result<void> ok;
    EXPECT_TRUE(ok.has_value());
}

TEST(Error, UnexpectedWorksWithCtad) {
    cbor::Error e{cbor::ErrorCode::missing_field, 3};
    cbor::Result<int> r = cbor::unexpected(e);
    EXPECT_EQ(r.error().code, cbor::ErrorCode::missing_field);
}

TEST(Error, TypeMismatchHelperFillsBothTypes) {
    cbor::Result<int> r = cbor::type_mismatch(cbor::ItemType::unsigned_int, cbor::ItemType::text_string, 9);
    EXPECT_EQ(r.error().code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(r.error().expected, cbor::ItemType::unsigned_int);
    EXPECT_EQ(r.error().actual, cbor::ItemType::text_string);
    EXPECT_EQ(r.error().offset, 9u);
}

// Errors bubble up from the leaf: the leaf's enclosing codec prepends its node first,
// then the next outer one, so nodes[0] ends up being the outermost.
TEST(Path, PrependBuildsRootFirstOrder) {
    cbor::Error e{cbor::ErrorCode::integer_overflow, 20};
    e.push_outer({cbor::PathNode::Kind::array_index, 5});    // innermost: vector element 5
    e.push_outer({cbor::PathNode::Kind::integer_key, 3});    // outer: field 3
    ASSERT_EQ(e.path.size, 2u);
    EXPECT_EQ(e.path.nodes[0].kind, cbor::PathNode::Kind::integer_key);
    EXPECT_EQ(e.path.nodes[0].value, 3);
    EXPECT_EQ(e.path.nodes[1].kind, cbor::PathNode::Kind::array_index);
    EXPECT_EQ(e.path.nodes[1].value, 5);
    EXPECT_FALSE(e.path_truncated);
}

TEST(Path, TruncationKeepsTheOutermostEight) {
    cbor::Error e{cbor::ErrorCode::type_mismatch, 0};
    // Push depth 10..1 from the leaf outward: values 10 (innermost) first, 1 (outermost) last.
    for (int64_t v = 10; v >= 1; --v) e.push_outer({cbor::PathNode::Kind::array_index, v});
    EXPECT_TRUE(e.path_truncated);
    ASSERT_EQ(e.path.size, cbor::Path::kCapacity);
    for (size_t i = 0; i < cbor::Path::kCapacity; ++i) {
        EXPECT_EQ(e.path.nodes[i].value, static_cast<int64_t>(i + 1)) << "node " << i;   // 1..8 kept, 9 and 10 dropped
    }
    EXPECT_EQ(e.code, cbor::ErrorCode::type_mismatch);   // unchanged by truncation
}
