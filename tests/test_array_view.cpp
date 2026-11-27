// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <algorithm>
#include <iterator>
#include <type_traits>
#include <vector>
#include <cbor-codec/parse.h>
#include "hex.h"

namespace cbor = safeheron::cbor;

// begin() and end() share one type, so the C++17 algorithms take them.
static_assert(std::is_same_v<decltype(std::declval<cbor::ArrayView>().begin()),
                             decltype(std::declval<cbor::ArrayView>().end())>);

TEST(ArrayView, IteratesInOrder) {
    auto in = hex("83 01 02 03");
    auto arr = *cbor::parse(in)->as_array();
    EXPECT_EQ(arr.size(), 3u);
    EXPECT_FALSE(arr.empty());
    std::vector<uint64_t> got;
    for (auto item : arr) got.push_back(*item.as_uint());
    EXPECT_EQ(got, (std::vector<uint64_t>{1, 2, 3}));
}

TEST(ArrayView, EmptyArray) {
    auto in = hex("80");
    auto arr = *cbor::parse(in)->as_array();
    EXPECT_EQ(arr.size(), 0u);
    EXPECT_TRUE(arr.empty());
    EXPECT_TRUE(arr.begin() == arr.end());
}

TEST(ArrayView, TaggedElementIsOneLogicalItem) {
    auto in = hex("82 c1 05 02");   // [1(5), 2]
    auto arr = *cbor::parse(in)->as_array();
    EXPECT_EQ(arr.size(), 2u);
    auto it = arr.begin();
    ASSERT_TRUE(it != arr.end());
    EXPECT_EQ((*it).type(), cbor::ItemType::tag);           // stops at the tag, does not see through it
    EXPECT_EQ(*(*it).tagged_value()->as_uint(), 5u);
    ++it;
    ASSERT_TRUE(it != arr.end());
    EXPECT_EQ(*(*it).as_uint(), 2u);
    ++it;
    EXPECT_TRUE(it == arr.end());
}

TEST(ArrayView, TaggedContainerElementIsOneLogicalItem) {
    auto in = hex("82 c1 82 01 02 03");   // [1([1, 2]), 3]
    auto arr = *cbor::parse(in)->as_array();
    EXPECT_EQ(arr.size(), 2u);
    auto it = arr.begin();
    ASSERT_TRUE(it != arr.end());
    EXPECT_EQ((*it).type(), cbor::ItemType::tag);
    auto inner = *(*it).tagged_value()->as_array();
    std::vector<uint64_t> got;
    for (auto item : inner) got.push_back(*item.as_uint());
    EXPECT_EQ(got, (std::vector<uint64_t>{1, 2}));
    ++it;   // over the tag and the whole tagged array
    ASSERT_TRUE(it != arr.end());
    EXPECT_EQ((*it).offset(), 5u);
    EXPECT_EQ(*(*it).as_uint(), 3u);
    ++it;
    EXPECT_TRUE(it == arr.end());
}

TEST(ArrayView, TagChainElementIsOneLogicalItem) {
    auto in = hex("82 c1 c2 05 02");   // [1(2(5)), 2]
    auto arr = *cbor::parse(in)->as_array();
    auto it = arr.begin();
    ASSERT_TRUE(it != arr.end());
    const cbor::ValueView outer = *it;
    EXPECT_EQ(*outer.tag(), 1u);
    const cbor::ValueView middle = *outer.tagged_value();
    EXPECT_EQ(*middle.tag(), 2u);
    EXPECT_EQ(*middle.tagged_value()->as_uint(), 5u);
    ++it;   // over the whole chain and the tagged value
    ASSERT_TRUE(it != arr.end());
    EXPECT_EQ((*it).offset(), 4u);
    EXPECT_EQ(*(*it).as_uint(), 2u);
    ++it;
    EXPECT_TRUE(it == arr.end());
}

TEST(ArrayView, IncrementAtEndStaysAtEnd) {
    auto in = hex("81 00");
    auto arr = *cbor::parse(in)->as_array();
    auto it = arr.begin();
    ++it;
    EXPECT_TRUE(it == arr.end());
    ++it;
    EXPECT_TRUE(it == arr.end());
    it++;
    EXPECT_TRUE(it == arr.end());
}

TEST(ArrayView, IteratorsCompareByPosition) {
    auto in = hex("82 01 02");
    auto arr = *cbor::parse(in)->as_array();
    auto a = arr.begin();
    auto b = arr.begin();
    EXPECT_TRUE(a == b);   // same element
    ++b;
    EXPECT_TRUE(a != b);
    ++a;
    EXPECT_TRUE(a == b);
    ++a;
    EXPECT_TRUE(a == arr.end());
    EXPECT_TRUE(b != arr.end());
    EXPECT_TRUE(arr.end() == cbor::ArrayView::iterator{});   // a default-constructed one is the end

    auto none = hex("80");
    auto empty = *cbor::parse(none)->as_array();
    EXPECT_TRUE(empty.begin() == empty.end());
}

TEST(ArrayView, WorksWithTheStandardAlgorithms) {
    auto in = hex("84 01 02 63 61 62 63 02");   // [1, 2, "abc", 2]
    auto arr = *cbor::parse(in)->as_array();
    const auto is_two = [](cbor::ValueView v) { return v.as_uint().value_or(0) == 2; };
    EXPECT_EQ(std::distance(arr.begin(), arr.end()), 4);
    EXPECT_EQ(std::count_if(arr.begin(), arr.end(), is_two), 2);
    EXPECT_TRUE(std::any_of(arr.begin(), arr.end(), [](cbor::ValueView v) {
        return v.type() == cbor::ItemType::text_string;
    }));
    auto it = std::find_if(arr.begin(), arr.end(), is_two);
    ASSERT_TRUE(it != arr.end());
    EXPECT_EQ((*it).offset(), 2u);
    const std::vector<cbor::ValueView> all(arr.begin(), arr.end());
    EXPECT_EQ(all.size(), 4u);
    EXPECT_EQ(all[2].offset(), 3u);
}

TEST(ArrayView, TwoByteCount) {
    std::vector<uint8_t> in = {0x99, 0x01, 0x00};   // array of 256, the count in 2 bytes
    in.resize(in.size() + 256, 0x00);
    auto arr = *cbor::parse(in)->as_array();
    EXPECT_EQ(arr.size(), 256u);
    size_t n = 0;
    for (auto item : arr) {
        EXPECT_EQ(*item.as_uint(), 0u);
        ++n;
    }
    EXPECT_EQ(n, 256u);
}

TEST(ArrayView, NestedContainersAreSkippedWhole) {
    auto in = hex("82 82 01 02 03");   // [[1, 2], 3]
    auto arr = *cbor::parse(in)->as_array();
    auto it = arr.begin();
    EXPECT_EQ((*it).type(), cbor::ItemType::array);
    EXPECT_EQ((*it).offset(), 1u);
    ++it;
    EXPECT_EQ((*it).type(), cbor::ItemType::unsigned_int);
    EXPECT_EQ((*it).offset(), 4u);
    EXPECT_EQ(*(*it).as_uint(), 3u);
    ++it;
    EXPECT_TRUE(it == arr.end());
}

TEST(ArrayView, NestedEmptyContainers) {
    auto in = hex("82 80 a0");   // [[], {}]
    auto arr = *cbor::parse(in)->as_array();
    std::vector<cbor::ItemType> types;
    for (auto item : arr) types.push_back(item.type());
    EXPECT_EQ(types, (std::vector<cbor::ItemType>{cbor::ItemType::array, cbor::ItemType::map}));
    auto inner = *(*arr.begin()).as_array();
    EXPECT_TRUE(inner.empty());
}

TEST(ArrayView, MultiplePassesAreIndependent) {
    auto in = hex("83 01 02 03");
    auto arr = *cbor::parse(in)->as_array();
    size_t first = 0, second = 0;
    for (auto item : arr) { (void)item; ++first; }
    for (auto item : arr) { (void)item; ++second; }
    EXPECT_EQ(first, 3u);
    EXPECT_EQ(second, 3u);
    auto a = arr.begin();
    auto b = arr.begin();
    ++a;
    EXPECT_EQ(*(*b).as_uint(), 1u);   // b did not move with a
    EXPECT_EQ(*(*a).as_uint(), 2u);
}

TEST(ArrayView, AsArrayOnNonArray) {
    auto in = hex("a0");
    auto r = cbor::parse(in)->as_array();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::type_mismatch);
    EXPECT_EQ(r.error().expected, cbor::ItemType::array);
    EXPECT_EQ(r.error().actual, cbor::ItemType::map);
}
