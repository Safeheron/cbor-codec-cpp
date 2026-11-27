// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <algorithm>
#include <iterator>
#include <string>
#include <vector>
#include <cbor-codec/parse.h>
#include "hex.h"

namespace cbor = safeheron::cbor;

TEST(MapView, IntegerKeys) {
    auto in = hex("a2 01 61 61 02 61 62");   // {1: "a", 2: "b"}
    auto map = *cbor::parse(in)->as_map();
    EXPECT_EQ(map.size(), 2u);
    std::vector<std::pair<uint64_t, std::string>> got;
    for (auto entry : map) {
        got.emplace_back(*entry.key.as_uint(), std::string(*entry.value.as_text_view()));
    }
    ASSERT_EQ(got.size(), 2u);
    EXPECT_EQ(got[0], (std::pair<uint64_t, std::string>{1, "a"}));
    EXPECT_EQ(got[1], (std::pair<uint64_t, std::string>{2, "b"}));
}

TEST(MapView, TextKeys) {
    auto in = hex("a1 63 6b 65 79 05");   // {"key": 5}
    auto map = *cbor::parse(in)->as_map();
    auto it = map.begin();
    ASSERT_TRUE(it != map.end());
    auto entry = *it;
    EXPECT_EQ(*entry.key.as_text_view(), "key");
    EXPECT_EQ(*entry.value.as_uint(), 5u);
    EXPECT_EQ(entry.key.offset(), 1u);
    EXPECT_EQ(entry.value.offset(), 5u);
}

TEST(MapView, AnyKeyType) {
    auto in = hex("a1 43 01 02 03 f5");   // {h'010203': true}
    auto map = *cbor::parse(in)->as_map();
    auto entry = *map.begin();
    EXPECT_EQ(entry.key.type(), cbor::ItemType::byte_string);
    EXPECT_TRUE(*entry.value.as_bool());
}

TEST(MapView, DuplicateKeysAreVisibleAtCoreLevel) {
    auto in = hex("a2 01 01 01 02");   // {1: 1, 1: 2}: the Core layer does not judge
    auto map = *cbor::parse(in)->as_map();
    std::vector<uint64_t> values;
    for (auto entry : map) values.push_back(*entry.value.as_uint());
    EXPECT_EQ(values, (std::vector<uint64_t>{1, 2}));
}

TEST(MapView, TagOnValueAndOnKey) {
    auto v = hex("a1 01 c1 05");   // {1: 1(5)}
    auto map = *cbor::parse(v)->as_map();
    auto e = *map.begin();
    EXPECT_EQ(e.value.type(), cbor::ItemType::tag);
    EXPECT_EQ(*e.value.tagged_value()->as_uint(), 5u);

    auto k = hex("a1 c1 01 05");   // {1(1): 5}: tag chain + key is one logical item
    auto map2 = *cbor::parse(k)->as_map();
    EXPECT_EQ(map2.size(), 1u);
    auto e2 = *map2.begin();
    EXPECT_EQ(e2.key.type(), cbor::ItemType::tag);
    EXPECT_EQ(*e2.value.as_uint(), 5u);
    auto it = map2.begin();
    ++it;
    EXPECT_TRUE(it == map2.end());
}

TEST(MapView, NestedMapValueIsSkippedWhole) {
    auto in = hex("a2 01 a1 02 03 04 05");   // {1: {2: 3}, 4: 5}
    auto map = *cbor::parse(in)->as_map();
    auto it = map.begin();
    EXPECT_EQ((*it).value.type(), cbor::ItemType::map);
    ++it;
    ASSERT_TRUE(it != map.end());
    EXPECT_EQ(*(*it).key.as_uint(), 4u);
    EXPECT_EQ(*(*it).value.as_uint(), 5u);
    ++it;
    EXPECT_TRUE(it == map.end());
}

TEST(MapView, EmptyMap) {
    auto in = hex("a0");
    auto map = *cbor::parse(in)->as_map();
    EXPECT_TRUE(map.empty());
    EXPECT_TRUE(map.begin() == map.end());
}

TEST(MapView, WorksWithTheStandardAlgorithms) {
    auto in = hex("a3 01 61 61 02 61 62 03 61 63");   // {1: "a", 2: "b", 3: "c"}
    auto map = *cbor::parse(in)->as_map();
    EXPECT_EQ(std::distance(map.begin(), map.end()), 3);
    auto it = std::find_if(map.begin(), map.end(), [](cbor::MapEntryView e) {
        return e.key.as_uint().value_or(0) == 2;
    });
    ASSERT_TRUE(it != map.end());
    EXPECT_EQ(*(*it).value.as_text_view(), "b");
    auto other = map.begin();
    ++other;
    EXPECT_TRUE(it == other);   // the same entry
    EXPECT_TRUE(map.end() == cbor::MapView::iterator{});
}

// Regression for the bug this fix addresses: parse() must not reject maps whose keys are not
// sorted by wire-byte-order (TinyCBOR's SfhCborValidateMapIsSorted was never asked for). Iteration
// order is always wire order.
TEST(MapView, UnsortedKeysParseInWireOrder) {
    {
        auto in = hex("a2 02 00 01 00");   // {2: 0, 1: 0}
        auto map = *cbor::parse(in)->as_map();
        std::vector<uint64_t> keys;
        for (auto entry : map) keys.push_back(*entry.key.as_uint());
        EXPECT_EQ(keys, (std::vector<uint64_t>{2, 1}));
    }
    {
        // {"module_id": 1, "digest": 2}: the Nitro-attestation key order.
        auto in = hex("a2 69 6d 6f 64 75 6c 65 5f 69 64 01 66 64 69 67 65 73 74 02");
        auto map = *cbor::parse(in)->as_map();
        std::vector<std::pair<std::string, uint64_t>> got;
        for (auto entry : map) {
            got.emplace_back(std::string(*entry.key.as_text_view()), *entry.value.as_uint());
        }
        ASSERT_EQ(got.size(), 2u);
        EXPECT_EQ(got[0], (std::pair<std::string, uint64_t>{"module_id", 1}));
        EXPECT_EQ(got[1], (std::pair<std::string, uint64_t>{"digest", 2}));
    }
    {
        auto in = hex("a2 61 62 00 61 61 00");   // {"b": 0, "a": 0}
        auto map = *cbor::parse(in)->as_map();
        std::vector<std::string> keys;
        for (auto entry : map) keys.push_back(std::string(*entry.key.as_text_view()));
        EXPECT_EQ(keys, (std::vector<std::string>{"b", "a"}));
    }
}

TEST(MapView, AsMapOnNonMap) {
    auto in = hex("80");
    auto r = cbor::parse(in)->as_map();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().expected, cbor::ItemType::map);
    EXPECT_EQ(r.error().actual, cbor::ItemType::array);
}
