// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <cbor-codec/format_error.h>

namespace cbor = safeheron::cbor;

TEST(FormatError, TypeMismatchWithPath) {
    cbor::Error e{cbor::ErrorCode::type_mismatch, 15};
    e.expected = cbor::ItemType::unsigned_int;
    e.actual   = cbor::ItemType::text_string;
    e.push_outer({cbor::PathNode::Kind::integer_key, 3});
    e.push_outer({cbor::PathNode::Kind::array_index, 0});
    e.push_outer({cbor::PathNode::Kind::integer_key, 2});
    EXPECT_EQ(cbor::format_error(e),
              "type_mismatch at offset 15\n"
              "  path: field(2) / index(0) / field(3)\n"
              "  expected: unsigned integer\n"
              "  actual: text string");
}

TEST(FormatError, NoPathNoTypes) {
    cbor::Error e{cbor::ErrorCode::missing_field, 12};
    EXPECT_EQ(cbor::format_error(e), "missing_field at offset 12");
}

TEST(FormatError, TextFieldIndexIsNotAWireKey) {
    cbor::Error e{cbor::ErrorCode::invalid_value, 4};
    e.push_outer({cbor::PathNode::Kind::text_field_index, 1});
    EXPECT_EQ(cbor::format_error(e), "invalid_value at offset 4\n  path: text_field(1)");
}

// A map entry's nodes hold no key (the key is input data), so they print without a value.
TEST(FormatError, MapNodesHaveNoValue) {
    cbor::Error e{cbor::ErrorCode::invalid_value, 7};
    e.push_outer({cbor::PathNode::Kind::array_index, 1});
    e.push_outer({cbor::PathNode::Kind::map_value, 0});
    e.push_outer({cbor::PathNode::Kind::integer_key, 4});
    EXPECT_EQ(cbor::format_error(e), "invalid_value at offset 7\n  path: field(4) / map_value / index(1)");

    cbor::Error k{cbor::ErrorCode::duplicate_key, 9};
    k.push_outer({cbor::PathNode::Kind::map_key, 0});
    EXPECT_EQ(cbor::format_error(k), "duplicate_key at offset 9\n  path: map_key");
}

// The path keeps the outermost nodes and drops the innermost, so the marker goes at the end.
TEST(FormatError, TruncatedPathIsMarkedAtTheInnerEnd) {
    cbor::Error e{cbor::ErrorCode::integer_overflow, 0};
    for (int64_t v = 10; v >= 1; --v) e.push_outer({cbor::PathNode::Kind::array_index, v});
    EXPECT_EQ(cbor::format_error(e),
              "integer_overflow at offset 0\n"
              "  path: index(1) / index(2) / index(3) / index(4) / index(5) / index(6) / index(7) / index(8) / ...");
}

TEST(FormatError, MalformedPrintsNativeCode) {
    cbor::Error e{cbor::ErrorCode::malformed, 0};
    e.native = 7;
    EXPECT_EQ(cbor::format_error(e), "malformed at offset 0\n  native: 7");
}

TEST(FormatError, EveryCodeHasAName) {
    for (int i = 0; i <= static_cast<int>(cbor::ErrorCode::invalid_view); ++i) {
        const char* s = cbor::to_string(static_cast<cbor::ErrorCode>(i));
        ASSERT_NE(s, nullptr);
        EXPECT_STRNE(s, "") << "code " << i;
    }
    EXPECT_STREQ(cbor::to_string(cbor::ItemType::negative_int), "negative integer");
    EXPECT_STREQ(cbor::to_string(cbor::ItemType::integer), "integer");
}
