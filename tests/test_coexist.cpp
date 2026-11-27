// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The library shares a program, and this translation unit, with a libcbor-style library and
// another copy of TinyCBOR (USAGE.md §8.3): both stand-ins are included first, with their own
// <cbor.h> names, guards and types, then the library. Built once with the stand-ins linked
// statically and once (not on Windows) as shared libraries.
#include <gtest/gtest.h>
#include <cstdint>
#include <vector>
#include <cbor.h>
#include <tinycbor/cbor.h>
#include <cbor-codec/cbor.h>

namespace cbor = safeheron::cbor;

TEST(Coexist, LibcborStyleLibraryWorks) {
    unsigned char buf[9];
    ASSERT_EQ(cbor_encode_uint(42, buf, sizeof buf), 2u);
    EXPECT_EQ(buf[0], 0x18);
    EXPECT_EQ(buf[1], 0x2a);
    ASSERT_EQ(libcbor_style_serialize_uint(500, buf, sizeof buf), 3u);   // the library's own call
    EXPECT_EQ(buf[0], 0x19);
    EXPECT_EQ(buf[1], 0x01);
    EXPECT_EQ(buf[2], 0xf4);
    ASSERT_EQ(cbor_encode_tag(1, buf, sizeof buf), 1u);
    EXPECT_EQ(buf[0], 0xc1);
    ASSERT_EQ(cbor_encode_null(buf, sizeof buf), 1u);
    EXPECT_EQ(buf[0], 0xf6);
}

TEST(Coexist, OtherTinycborCopyWorks) {
    CborValue it;
    EXPECT_EQ(cbor_parser_init("marker", &it), 7);
    EXPECT_EQ(cbor_value_get_type(&it), CborMapType);
    EXPECT_EQ(tinycbor_style_probe(), CborMapType);   // the library's own call
}

TEST(Coexist, ThisLibraryWorks) {
    // The primitives whose TinyCBOR counterparts collide by name: encode_null (inline in
    // TinyCBOR's header, so a weak definition in debug builds), encode_uint and encode_tag.
    std::vector<std::uint8_t> null_item, uint_item, tag_item;
    {
        cbor::Encoder e(null_item);
        ASSERT_TRUE(e.encode_null().has_value());
        ASSERT_TRUE(e.finish().has_value());
    }
    {
        cbor::Encoder e(uint_item);
        ASSERT_TRUE(e.encode_uint(42).has_value());
        ASSERT_TRUE(e.finish().has_value());
    }
    {
        cbor::Encoder e(tag_item);
        ASSERT_TRUE(e.encode_tag(1).has_value());
        ASSERT_TRUE(e.encode_uint(2).has_value());
        ASSERT_TRUE(e.finish().has_value());
    }
    EXPECT_EQ(null_item, (std::vector<std::uint8_t>{0xf6}));
    EXPECT_EQ(uint_item, (std::vector<std::uint8_t>{0x18, 0x2a}));
    EXPECT_EQ(tag_item, (std::vector<std::uint8_t>{0xc1, 0x02}));

    // Reading goes through TinyCBOR's cbor_value_get_type, inline as well.
    auto null_view = cbor::parse(null_item);
    auto uint_view = cbor::parse(uint_item);
    auto tag_view = cbor::parse(tag_item);
    ASSERT_TRUE(null_view.has_value() && uint_view.has_value() && tag_view.has_value());
    EXPECT_EQ(null_view->type(), cbor::ItemType::null);
    EXPECT_EQ(uint_view->type(), cbor::ItemType::unsigned_int);
    EXPECT_EQ(tag_view->type(), cbor::ItemType::tag);
}
