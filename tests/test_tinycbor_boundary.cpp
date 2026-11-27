// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The views keep TinyCBOR state as private members: no public constructor or
// member function takes or returns the internal cursor; library code goes through
// detail::Access.
#include <gtest/gtest.h>
#include <type_traits>
#include <utility>
#include <vector>
#include <cbor-codec/cbor.h>
#include "hex.h"

namespace cbor = safeheron::cbor;
using Cursor = cbor::detail::Cursor;

template <typename T, typename = void>
struct has_public_cursor : std::false_type {};
template <typename T>
struct has_public_cursor<T, std::void_t<decltype(std::declval<const T&>().cursor())>>
    : std::true_type {};

static_assert(!std::is_constructible_v<cbor::ValueView, const Cursor&>);
static_assert(!std::is_constructible_v<cbor::ArrayView, const Cursor&>);
static_assert(!std::is_constructible_v<cbor::MapView, const Cursor&>);
static_assert(!std::is_constructible_v<cbor::ArrayView::iterator, const Cursor&, bool>);
static_assert(!std::is_constructible_v<cbor::MapView::iterator, const Cursor&, bool>);
static_assert(!has_public_cursor<cbor::ValueView>::value);

// Copies and moves re-point the parser pointer, which a memberwise copy would not, so the type
// must stay non-trivial; views stay cheap values that copy and move without throwing.
static_assert(!std::is_trivially_copyable_v<Cursor>);
static_assert(std::is_nothrow_move_constructible_v<Cursor>);
static_assert(std::is_nothrow_move_assignable_v<Cursor>);
static_assert(std::is_nothrow_copy_constructible_v<cbor::ValueView>);
static_assert(std::is_nothrow_move_constructible_v<cbor::ValueView>);

TEST(TinyCborBoundary, MovedCursorPointsAtItsOwnParser) {
    auto in = hex("82 01 02");
    Cursor original = cbor::detail::Access::cursor(*cbor::parse(in));
    Cursor moved = std::move(original);
    EXPECT_EQ(moved.value.parser, &moved.parser);
    Cursor assigned;
    assigned = std::move(moved);
    EXPECT_EQ(assigned.value.parser, &assigned.parser);
}

TEST(TinyCborBoundary, AccessRoundTrip) {
    auto in = hex("83 01 02 03");
    const cbor::ValueView root = *cbor::parse(in);
    const cbor::ValueView again = cbor::detail::Access::make_value(cbor::detail::Access::cursor(root));
    EXPECT_EQ(again.type(), cbor::ItemType::array);
    EXPECT_EQ(again.offset(), 0u);
    EXPECT_EQ(again.as_array()->size(), 3u);
}

// The encoder reads SfhCborEncoder::remaining (detail/encoder_frame.h). Pin the TinyCBOR v7.0
// contract it relies on: root 2; an array of n holds n + 1 and a map of n pairs 2n + 1; the
// parent loses one when a container is created; one less per item; tags do not count.
TEST(TinyCborBoundary, EncoderRemainingContract) {
    uint8_t buf[32];
    SfhCborEncoder root;
    sfh_cbor_encoder_init(&root, buf, sizeof buf, 0);
    EXPECT_EQ(root.remaining, 2u);
    SfhCborEncoder array;
    ASSERT_EQ(sfh_cbor_encoder_create_array(&root, &array, 3), SfhCborNoError);
    EXPECT_EQ(root.remaining, 1u);
    EXPECT_EQ(array.remaining, 4u);
    ASSERT_EQ(sfh_cbor_encode_tag(&array, 1), SfhCborNoError);
    EXPECT_EQ(array.remaining, 4u);
    ASSERT_EQ(sfh_cbor_encode_uint(&array, 5), SfhCborNoError);
    EXPECT_EQ(array.remaining, 3u);
    SfhCborEncoder map;
    ASSERT_EQ(sfh_cbor_encoder_create_map(&array, &map, 2), SfhCborNoError);
    EXPECT_EQ(array.remaining, 2u);
    EXPECT_EQ(map.remaining, 5u);
}
