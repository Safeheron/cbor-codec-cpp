// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <cbor-codec/parse.h>
#include "hex.h"

namespace cbor = safeheron::cbor;

// Well-formed indefinite-length items pass parse(); only the view accessors that would read them
// report unsupported_indefinite_length. So a message decodes unless the reader reads such an
// item: one in a skipped unknown field or an element left unread does no harm (USAGE.md §8.1).
TEST(IndefiniteLength, StructurallyValidInputParses) {
    const char* cases[] = {
        "9f 01 02 ff",                        // [_ 1, 2]
        "bf 01 02 ff",                         // {_ 1: 2}
        "5f 41 01 41 02 ff",                   // (_ h'01', h'02')
        "7f 61 61 61 62 ff",                   // (_ "a", "b")
        "9f ff",                               // [_ ]
        "5f ff",                               // (_ )
        "a1 01 9f 01 ff",                      // {1: [_ 1]}
        "83 01 9f 01 7f 61 61 ff ff 03",        // [1, [_ 1, (_ "a")], 3]
    };
    for (const char* c : cases) {
        auto in = hex(c);
        auto r = cbor::parse(in);
        EXPECT_TRUE(r.has_value()) << c;
    }
}

TEST(IndefiniteLength, ReadingReportsUnsupported) {
    {
        auto in = hex("5f 41 01 41 02 ff");   // (_ h'01', h'02')
        auto v  = *cbor::parse(in);
        EXPECT_EQ(v.type(), cbor::ItemType::byte_string);
        // Without this check, sfh_cbor_value_get_byte_string_chunk would return only the first chunk
        // (1 of 2 bytes), silently truncating the string.
        auto r = v.as_bytes_view();
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(r.error().code, cbor::ErrorCode::unsupported_indefinite_length);
        EXPECT_EQ(r.error().offset, 0u);
    }
    {
        auto in = hex("7f 61 61 61 62 ff");   // (_ "a", "b")
        auto v  = *cbor::parse(in);
        EXPECT_EQ(v.type(), cbor::ItemType::text_string);
        auto r = v.as_text_view();
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(r.error().code, cbor::ErrorCode::unsupported_indefinite_length);
        EXPECT_EQ(r.error().offset, 0u);
    }
    {
        auto in = hex("9f 01 02 ff");   // [_ 1, 2]
        auto v  = *cbor::parse(in);
        EXPECT_EQ(v.type(), cbor::ItemType::array);
        auto r = v.as_array();
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(r.error().code, cbor::ErrorCode::unsupported_indefinite_length);
        EXPECT_EQ(r.error().offset, 0u);
    }
    {
        auto in = hex("bf 01 02 ff");   // {_ 1: 2}
        auto v  = *cbor::parse(in);
        EXPECT_EQ(v.type(), cbor::ItemType::map);
        auto r = v.as_map();
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(r.error().code, cbor::ErrorCode::unsupported_indefinite_length);
        EXPECT_EQ(r.error().offset, 0u);
    }
}

TEST(IndefiniteLength, SkippedWhenNotRead) {
    // [1, [_ 1, (_ "a")], 3]: the indefinite array and the indefinite string inside it are never
    // read, only skipped during iteration, which TinyCBOR's advance handles.
    auto in = hex("83 01 9f 01 7f 61 61 ff ff 03");
    auto arr = *cbor::parse(in)->as_array();
    EXPECT_EQ(arr.size(), 3u);
    auto it = arr.begin();
    ASSERT_TRUE(it != arr.end());
    EXPECT_EQ((*it).offset(), 1u);
    EXPECT_EQ(*(*it).as_uint(), 1u);
    ++it;
    ASSERT_TRUE(it != arr.end());
    EXPECT_EQ((*it).offset(), 2u);
    EXPECT_EQ((*it).type(), cbor::ItemType::array);
    auto inner = (*it).as_array();
    ASSERT_FALSE(inner.has_value());
    EXPECT_EQ(inner.error().code, cbor::ErrorCode::unsupported_indefinite_length);
    EXPECT_EQ(inner.error().offset, 2u);
    ++it;
    ASSERT_TRUE(it != arr.end());
    EXPECT_EQ((*it).offset(), 9u);
    EXPECT_EQ(*(*it).as_uint(), 3u);
    ++it;
    EXPECT_TRUE(it == arr.end());
}

TEST(IndefiniteLength, IndefiniteKeyAndValueInADefiniteMap) {
    // {(_ "a"): 5, 1: [_ ]}
    auto in = hex("a2 7f 61 61 ff 05 01 9f ff");
    auto map = *cbor::parse(in)->as_map();
    EXPECT_EQ(map.size(), 2u);
    auto it = map.begin();
    ASSERT_TRUE(it != map.end());
    auto e1 = *it;
    EXPECT_EQ(e1.key.offset(), 1u);
    EXPECT_EQ(e1.key.type(), cbor::ItemType::text_string);
    auto k1 = e1.key.as_text_view();
    ASSERT_FALSE(k1.has_value());
    EXPECT_EQ(k1.error().code, cbor::ErrorCode::unsupported_indefinite_length);
    EXPECT_EQ(k1.error().offset, 1u);
    EXPECT_EQ(e1.value.offset(), 5u);
    EXPECT_EQ(*e1.value.as_uint(), 5u);
    ++it;
    ASSERT_TRUE(it != map.end());
    auto e2 = *it;
    EXPECT_EQ(e2.key.offset(), 6u);
    EXPECT_EQ(*e2.key.as_uint(), 1u);
    EXPECT_EQ(e2.value.offset(), 7u);
    auto v2 = e2.value.as_array();
    ASSERT_FALSE(v2.has_value());
    EXPECT_EQ(v2.error().code, cbor::ErrorCode::unsupported_indefinite_length);
    EXPECT_EQ(v2.error().offset, 7u);
    ++it;
    EXPECT_TRUE(it == map.end());
}

TEST(IndefiniteLength, TaggedIndefiniteContainer) {
    auto in = hex("c1 9f ff");   // 1([_ ])
    auto v  = *cbor::parse(in);
    auto tagged = v.tagged_value();
    ASSERT_TRUE(tagged.has_value());
    EXPECT_EQ(tagged->type(), cbor::ItemType::array);
    EXPECT_EQ(tagged->offset(), 1u);
    auto r = tagged->as_array();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::unsupported_indefinite_length);
    EXPECT_EQ(r.error().offset, 1u);
}
