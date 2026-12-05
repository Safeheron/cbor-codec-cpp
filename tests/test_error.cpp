// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <type_traits>
#include <cbor-codec/error.h>

namespace cbor = safeheron::cbor;

static_assert(std::is_aggregate_v<cbor::Error>);
static_assert(std::is_nothrow_copy_constructible_v<cbor::Error>);
static_assert(sizeof(cbor::Error) <= 184,
              "Error stays as small as the 8-node layout plus 16 bytes");

namespace {

// Pushes nodes integer_key 1..n, 1 first (innermost), as nested codecs do.
cbor::Error nested(int n) {
    cbor::Error e{cbor::ErrorCode::type_mismatch, 0};
    for (int v = 1; v <= n; ++v) e.push_outer({cbor::PathNode::Kind::integer_key, v});
    return e;
}

}  // namespace

TEST(Error, AggregateInitFromCodeAndOffset) {
    cbor::Error e{cbor::ErrorCode::type_mismatch, 15};
    EXPECT_EQ(e.code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(e.offset, 15u);
    EXPECT_EQ(e.expected, cbor::ItemType::unknown);
    EXPECT_EQ(e.actual, cbor::ItemType::unknown);
    EXPECT_EQ(e.path.size(), 0u);
    EXPECT_EQ(e.path.depth(), 0u);
    EXPECT_FALSE(e.path.truncated());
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
// then the next outer one, so path[0] ends up being the outermost.
TEST(Path, PrependBuildsRootFirstOrder) {
    cbor::Error e{cbor::ErrorCode::integer_overflow, 20};
    e.push_outer({cbor::PathNode::Kind::array_index, 5});    // innermost: vector element 5
    e.push_outer({cbor::PathNode::Kind::integer_key, 3});    // outer: field 3
    ASSERT_EQ(e.path.size(), 2u);
    EXPECT_EQ(e.path[0].kind, cbor::PathNode::Kind::integer_key);
    EXPECT_EQ(e.path[0].value, 3);
    EXPECT_EQ(e.path[1].kind, cbor::PathNode::Kind::array_index);
    EXPECT_EQ(e.path[1].value, 5);
    EXPECT_FALSE(e.path.truncated());
}

TEST(Path, KeepsOrderOutermostFirst) {
    const auto e = nested(3);
    ASSERT_EQ(e.path.size(), 3u);
    EXPECT_EQ(e.path.depth(), 3u);
    EXPECT_FALSE(e.path.truncated());
    EXPECT_EQ(e.path[0].value, 3);
    EXPECT_EQ(e.path[1].value, 2);
    EXPECT_EQ(e.path[2].value, 1);
    EXPECT_EQ(e.path[0].kind, cbor::PathNode::Kind::integer_key);
    EXPECT_TRUE(e.path[0].name.empty());
}

TEST(Path, SixteenNodesAreNotTruncated) {
    const auto e = nested(16);
    ASSERT_EQ(e.path.size(), 16u);
    EXPECT_EQ(e.path.depth(), 16u);
    EXPECT_FALSE(e.path.truncated());
    for (std::size_t i = 0; i < 16; ++i) {
        EXPECT_EQ(e.path[i].value, static_cast<int64_t>(16 - i)) << "node " << i;
    }
}

TEST(Path, KeepsOutermostAndInnermostEight) {
    const auto e = nested(19);
    ASSERT_EQ(e.path.size(), 16u);
    EXPECT_EQ(e.path.depth(), 19u);
    EXPECT_TRUE(e.path.truncated());
    for (std::size_t i = 0; i < 8; ++i) {
        EXPECT_EQ(e.path[i].value, static_cast<int64_t>(19 - i)) << "node " << i;   // 19..12
    }
    for (std::size_t i = 8; i < 16; ++i) {
        EXPECT_EQ(e.path[i].value, static_cast<int64_t>(16 - i)) << "node " << i;   // 8..1
    }
    EXPECT_EQ(e.code, cbor::ErrorCode::type_mismatch);   // unchanged by truncation
}

// The node dropped is the innermost of the outer half: 9, the ninth from the outside.
TEST(Path, SeventeenDropsOne) {
    const auto e = nested(17);
    ASSERT_EQ(e.path.size(), 16u);
    EXPECT_EQ(e.path.depth(), 17u);
    EXPECT_TRUE(e.path.truncated());
    EXPECT_EQ(e.path[0].value, 17);
    EXPECT_EQ(e.path[7].value, 10);
    EXPECT_EQ(e.path[8].value, 8);
    EXPECT_EQ(e.path[15].value, 1);
}

TEST(Path, DepthStopsAtItsMaximum) {
    const auto e = nested(70000);
    EXPECT_EQ(e.path.depth(), 65535u);   // stays at the maximum, does not wrap
    EXPECT_EQ(e.path.size(), 16u);
    EXPECT_TRUE(e.path.truncated());
    EXPECT_EQ(e.path[0].value, 70000);
    EXPECT_EQ(e.path[15].value, 1);
}

// A text_key node a custom Codec adds keeps its index only: the path has no room for the name.
TEST(Path, CustomTextKeyHasNoName) {
    cbor::Error e{cbor::ErrorCode::invalid_value, 0};
    e.push_outer({cbor::PathNode::Kind::text_key, 1});
    e.push_outer({cbor::PathNode::Kind::text_key, 2, "given"});
    ASSERT_EQ(e.path.size(), 2u);
    EXPECT_EQ(e.path[0].kind, cbor::PathNode::Kind::text_key);
    EXPECT_EQ(e.path[0].value, 2);
    EXPECT_TRUE(e.path[0].name.empty());
    EXPECT_EQ(e.path[1].kind, cbor::PathNode::Kind::text_key);
    EXPECT_EQ(e.path[1].value, 1);
    EXPECT_TRUE(e.path[1].name.empty());
}

// Whatever kind a node from outside claims, its value is kept as data and never read as a
// reference to a key table entry.
TEST(Path, NoNodeFromOutsideIsTakenForAKeyReference) {
    for (int k = 0; k < 256; ++k) {
        cbor::Error e{cbor::ErrorCode::invalid_value, 0};
        e.push_outer({static_cast<cbor::PathNode::Kind>(k), 7});
        ASSERT_EQ(e.path.size(), 1u);
        EXPECT_EQ(e.path[0].value, 7) << "kind " << k;
        EXPECT_TRUE(e.path[0].name.empty()) << "kind " << k;
    }
}
