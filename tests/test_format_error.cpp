// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// format_error(): one line, "<code> at <path>, offset <n>: <description>" (USAGE.md §3.2).
#include <gtest/gtest.h>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>
#include <cbor-codec/decode.h>
#include <cbor-codec/format_error.h>
#include <cbor-codec/format_error_typed.h>
#include <cbor-codec/parse.h>
#include <cbor-codec/struct_mapping.h>
#include "hex.h"

namespace cbor = safeheron::cbor;
using cbor::ErrorCode;
using cbor::ItemType;
using cbor::PathNode;

namespace {

// Pushes nodes innermost first, as nested codecs do: the outermost node goes last.
cbor::Error with_path(cbor::Error e, const std::vector<PathNode>& outermost_first) {
    for (auto it = outermost_first.rbegin(); it != outermost_first.rend(); ++it) e.push_outer(*it);
    return e;
}

PathNode int_key(int64_t k) { return {PathNode::Kind::integer_key, k}; }
PathNode idx(int64_t i) { return {PathNode::Kind::array_index, i}; }

struct Point {
    uint64_t x = 0;
    uint64_t y = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Point::x), cbor::field<2>(&Point::y));
    }
};

struct Shape {
    std::string        name;
    std::vector<Point> points;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field("name", &Shape::name),
                               cbor::field("points", &Shape::points));
    }
};

// Keys that are not letters, digits, '_' and '-' only, or that start with a digit, are quoted.
struct OddKeys {
    uint64_t dot = 0, quote = 0, space = 0, digit = 0, empty = 0, backslash = 0, plain = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field("a.b", &OddKeys::dot),
                               cbor::field("say \"hi\"", &OddKeys::quote),
                               cbor::field("a b", &OddKeys::space),
                               cbor::field("1st", &OddKeys::digit),
                               cbor::field("", &OddKeys::empty),
                               cbor::field("back\\slash", &OddKeys::backslash),
                               cbor::field("Plain_key-2", &OddKeys::plain));
    }
};

// Keys with control characters: escaped inside the quotes, so the line stays one line.
struct ControlKeys {
    uint64_t newline = 0, tab = 0, del = 0, nul = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field("v\nx", &ControlKeys::newline),
                               cbor::field("tab\tkey", &ControlKeys::tab),
                               cbor::field("del\x7f", &ControlKeys::del),
                               cbor::field(std::string_view("nul\0x", 5), &ControlKeys::nul));
    }
};

// A key declared as a default-constructed string_view (null data()) is still a declared key.
struct NullKey {
    uint64_t m = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field(std::string_view{}, &NullKey::m));
    }
};

struct Node {
    std::string       name;
    std::vector<Node> children;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field("name", &Node::name),
                               cbor::field("children", &Node::children));
    }
};

void append_text(std::vector<uint8_t>& out, std::string_view s) {
    out.push_back(static_cast<uint8_t>(0x60 + s.size()));   // shorter than 24 bytes
    out.insert(out.end(), s.begin(), s.end());
}

// {key: "x"}: the value is at offset 2 + key.size().
std::vector<uint8_t> text_under(std::string_view key) {
    std::vector<uint8_t> out{0xa1};
    append_text(out, key);
    append_text(out, "x");
    return out;
}

// Ten nested nodes, {"name": "n0", "children": [{"name": "n1", "children": [... {"name": 7}]}]},
// the bottom name an integer at offset 177. The full path has 19 nodes: "children" and [0] for
// each of the nine upper levels, then "name".
std::vector<uint8_t> ten_level_tree() {
    std::vector<uint8_t> out;
    for (char level = '0'; level <= '8'; ++level) {
        out.push_back(0xa2);
        append_text(out, "name");
        append_text(out, std::string{'n', level});
        append_text(out, "children");
        out.push_back(0x81);
    }
    out.push_back(0xa1);
    append_text(out, "name");
    out.push_back(0x07);
    return out;
}

// The line for the error decode<T> reports; format_error<T> gives the same line.
template <typename T>
std::string line_of(const std::vector<uint8_t>& input) {
    auto r = cbor::decode<T>(input);
    EXPECT_FALSE(r.has_value());
    if (r) return "decoded";
    EXPECT_EQ(cbor::format_error<T>(r.error()), cbor::format_error(r.error()));
    return cbor::format_error(r.error());
}

}  // namespace

TEST(FormatError, IntegerKeysAndIndex) {
    cbor::Error e = with_path({ErrorCode::type_mismatch, 15}, {int_key(2), idx(0), int_key(3)});
    e.expected = ItemType::unsigned_int;
    e.actual   = ItemType::text_string;
    EXPECT_EQ(cbor::format_error(e),
              "type_mismatch at field(2)[0].field(3), offset 15: "
              "expected an unsigned integer, got a text string");
}

// No path recorded: the line says nothing about where in the message the item is.
TEST(FormatError, NoPath) {
    EXPECT_EQ(cbor::format_error(cbor::Error{ErrorCode::missing_field, 12}),
              "missing_field at offset 12: a required field is missing");
}

TEST(FormatError, LengthMismatch) {
    const cbor::Error e = with_path({ErrorCode::length_mismatch, 3}, {int_key(1)});
    EXPECT_EQ(cbor::format_error(e),
              "length_mismatch at field(1), offset 3: the length does not match the type");
}

// A map entry shows its position and whether the key or the value is at fault, never the key.
TEST(FormatError, MapEntries) {
    const cbor::Error e = with_path({ErrorCode::duplicate_key, 9},
                                    {{PathNode::Kind::map_value, 1}, {PathNode::Kind::map_key, 0}});
    EXPECT_EQ(cbor::format_error(e),
              "duplicate_key at entry(1).value.entry(0).key, offset 9: "
              "a map key appears more than once");
}

// A text_key node a custom Codec adds has no name: it shows its field-table position.
// A kind outside the enum, as a custom Codec could push one: written with its number and value,
// not dropped from the path.
TEST(FormatError, UnknownKind) {
    cbor::Error e{ErrorCode::invalid_value, 3};
    e.push_outer({static_cast<cbor::PathNode::Kind>(9), 5});
    e.push_outer({cbor::PathNode::Kind::integer_key, 1});
    EXPECT_EQ(cbor::format_error(e),
              "invalid_value at field(1).node(9:5), offset 3: "
              "the value is not one the type accepts");
}

TEST(FormatError, CustomTextKey) {
    cbor::Error e{ErrorCode::invalid_value, 4};
    e.push_outer({PathNode::Kind::text_key, 1});
    EXPECT_EQ(cbor::format_error(e),
              "invalid_value at text_field(1), offset 4: the value is not one the type accepts");
}

// 19 nodes field(0) [1] field(2) ... field(18): nodes 8 to 10 are not recorded, and the inner
// part starts with [11], with no '.' before it.
TEST(FormatError, TruncatedInnerStartsWithIndex) {
    std::vector<PathNode> nodes;
    for (int64_t p = 0; p < 19; ++p) nodes.push_back(p % 2 == 0 ? int_key(p) : idx(p));
    const cbor::Error e = with_path({ErrorCode::integer_overflow, 40}, nodes);
    EXPECT_EQ(cbor::format_error(e),
              "integer_overflow at field(0)[1].field(2)[3].field(4)[5].field(6)[7]"
              " ... (3 levels not recorded) ... "
              "[11].field(12)[13].field(14)[15].field(16)[17].field(18)"
              ", offset 40: the integer does not fit the target type");
}

// 19 nodes [0] field(1) [2] ... [18]: the inner part starts with field(11), not .field(11).
TEST(FormatError, TruncatedInnerStartsWithField) {
    std::vector<PathNode> nodes;
    for (int64_t p = 0; p < 19; ++p) nodes.push_back(p % 2 == 0 ? idx(p) : int_key(p));
    const cbor::Error e = with_path({ErrorCode::integer_overflow, 40}, nodes);
    EXPECT_EQ(cbor::format_error(e),
              "integer_overflow at [0].field(1)[2].field(3)[4].field(5)[6].field(7)"
              " ... (3 levels not recorded) ... "
              "field(11)[12].field(13)[14].field(15)[16].field(17)[18]"
              ", offset 40: the integer does not fit the target type");
}

TEST(FormatError, OneLevelNotRecorded) {
    std::vector<PathNode> nodes;
    for (int64_t p = 0; p < 17; ++p) nodes.push_back(idx(p));
    EXPECT_EQ(cbor::format_error(with_path({ErrorCode::integer_overflow, 0}, nodes)),
              "integer_overflow at [0][1][2][3][4][5][6][7]"
              " ... (1 level not recorded) ... "
              "[9][10][11][12][13][14][15][16]"
              ", offset 0: the integer does not fit the target type");

    // Sixteen nodes fit: nothing is left out.
    nodes.pop_back();
    EXPECT_EQ(cbor::format_error(with_path({ErrorCode::integer_overflow, 0}, nodes)),
              "integer_overflow at [0][1][2][3][4][5][6][7][8][9][10][11][12][13][14][15]"
              ", offset 0: the integer does not fit the target type");
}

// Every type takes an article except null and undefined.
TEST(FormatError, NullHasNoArticle) {
    cbor::Error e{ErrorCode::type_mismatch, 0};
    e.expected = ItemType::unsigned_int;
    e.actual   = ItemType::null;
    EXPECT_EQ(cbor::format_error(e),
              "type_mismatch at offset 0: expected an unsigned integer, got null");

    const std::pair<ItemType, const char*> phrases[] = {
        {ItemType::unsigned_int, "an unsigned integer"},
        {ItemType::negative_int, "a negative integer"},
        {ItemType::byte_string, "a byte string"},
        {ItemType::text_string, "a text string"},
        {ItemType::array, "an array"},
        {ItemType::map, "a map"},
        {ItemType::tag, "a tag"},
        {ItemType::boolean, "a boolean"},
        {ItemType::null, "null"},
        {ItemType::undefined, "undefined"},
        {ItemType::simple, "a simple value"},
        {ItemType::float16, "a float16"},
        {ItemType::float32, "a float32"},
        {ItemType::float64, "a float64"},
        {ItemType::integer, "an integer"},
        {ItemType::unknown, "an unknown item"},
    };
    for (const auto& [type, phrase] : phrases) {
        e.expected = type;
        e.actual   = ItemType::integer;
        EXPECT_EQ(cbor::format_error(e), std::string("type_mismatch at offset 0: expected ") +
                                             phrase + ", got an integer");
    }
}

// Encoding errors, allocation failures and invalid views have no place in any input: no path,
// no offset, even when the error object holds them.
TEST(FormatError, EncodingErrorsHaveNoPlace) {
    EXPECT_EQ(cbor::format_error(with_path({ErrorCode::buffer_too_small, 5}, {int_key(1)})),
              "buffer_too_small: the fixed buffer is too small");
    EXPECT_EQ(cbor::format_error(cbor::Error{ErrorCode::invalid_view, 0}),
              "invalid_view: a view has a null data() and a non-zero size");
    EXPECT_EQ(cbor::format_error(cbor::Error{ErrorCode::out_of_memory, 8}),
              "out_of_memory: memory allocation failed");
}

// TinyCBOR's own error number stays in Error::native and is not printed.
TEST(FormatError, MalformedShowsNoNative) {
    cbor::Error e{ErrorCode::malformed, 0};
    e.native = 7;
    EXPECT_EQ(cbor::format_error(e), "malformed at offset 0: the input is not well-formed CBOR");
}

TEST(FormatError, EveryCodeHasADescription) {
    constexpr int last = static_cast<int>(ErrorCode::invalid_view);
    for (int i = 0; i <= last; ++i) {
        const auto code = static_cast<ErrorCode>(i);
        EXPECT_STRNE(cbor::to_string(code), "unknown_error") << "code " << i;
        const std::string line = cbor::format_error(cbor::Error{code, 3});
        const std::size_t colon = line.find(": ");
        ASSERT_NE(colon, std::string::npos) << line;
        EXPECT_LT(colon + 2, line.size()) << line;
    }

    // The whole line for each code, in declaration order: the decoding groups give an offset,
    // the rest do not.
    const std::pair<ErrorCode, const char*> lines[] = {
        {ErrorCode::malformed, "malformed at offset 3: the input is not well-formed CBOR"},
        {ErrorCode::truncated, "truncated at offset 3: the input ends inside an item"},
        {ErrorCode::invalid_utf8, "invalid_utf8 at offset 3: a text string is not valid UTF-8"},
        {ErrorCode::trailing_data, "trailing_data at offset 3: bytes follow the end of the item"},
        {ErrorCode::nesting_too_deep,
         "nesting_too_deep at offset 3: nested deeper than the build allows "
         "(CBOR_CODEC_MAX_NESTING)"},
        {ErrorCode::type_mismatch,
         "type_mismatch at offset 3: expected an unknown item, got an unknown item"},
        {ErrorCode::integer_overflow,
         "integer_overflow at offset 3: the integer does not fit the target type"},
        {ErrorCode::unsupported_indefinite_length,
         "unsupported_indefinite_length at offset 3: indefinite-length items cannot be read"},
        {ErrorCode::length_mismatch,
         "length_mismatch at offset 3: the length does not match the type"},
        {ErrorCode::missing_field, "missing_field at offset 3: a required field is missing"},
        {ErrorCode::duplicate_field,
         "duplicate_field at offset 3: a field appears more than once"},
        {ErrorCode::duplicate_key, "duplicate_key at offset 3: a map key appears more than once"},
        {ErrorCode::invalid_value,
         "invalid_value at offset 3: the value is not one the type accepts"},
        {ErrorCode::unknown_field,
         "unknown_field at offset 3: a field the type does not declare"},
        {ErrorCode::out_of_memory, "out_of_memory: memory allocation failed"},
        {ErrorCode::output_error, "output_error: the output container failed"},
        {ErrorCode::buffer_too_small, "buffer_too_small: the fixed buffer is too small"},
        {ErrorCode::input_overlaps_output,
         "input_overlaps_output: a value to encode lies in the output's memory"},
        {ErrorCode::encoder_misuse, "encoder_misuse: the Encoder was used out of order"},
        {ErrorCode::too_few_items, "too_few_items: a container got fewer items than declared"},
        {ErrorCode::too_many_items, "too_many_items: a container got more items than declared"},
        {ErrorCode::invalid_view, "invalid_view: a view has a null data() and a non-zero size"},
    };
    ASSERT_EQ(std::size(lines), static_cast<std::size_t>(last + 1));
    for (std::size_t i = 0; i < std::size(lines); ++i) {
        EXPECT_EQ(static_cast<std::size_t>(lines[i].first), i);
        EXPECT_EQ(cbor::format_error(cbor::Error{lines[i].first, 3}), lines[i].second);
    }
}

// {"name": "tri", "points": [{1: 1, 2: 2}, {1: 3, 2: "y"}]}
TEST(FormatError, ShapeFromRealInput) {
    EXPECT_EQ(line_of<Shape>(hex("a2 64 6e616d65 63 747269 66 706f696e7473 82"
                                 " a2 01 01 02 02 a2 01 03 02 61 79")),
              "type_mismatch at points[1].field(2), offset 27: "
              "expected an unsigned integer, got a text string");
    // {"name": "tri", "points": [{1: 1}]}
    EXPECT_EQ(line_of<Shape>(hex("a2 64 6e616d65 63 747269 66 706f696e7473 81 a1 01 01")),
              "missing_field at points[0].field(2), offset 18: a required field is missing");
}

TEST(FormatError, QuotedTextKeysFromRealInput) {
    const std::string tail = ": expected an unsigned integer, got a text string";
    EXPECT_EQ(line_of<NullKey>(text_under("")),
              R"x(type_mismatch at field(""), offset 2)x" + tail);
    EXPECT_EQ(line_of<OddKeys>(text_under("a.b")),
              R"x(type_mismatch at field("a.b"), offset 5)x" + tail);
    EXPECT_EQ(line_of<OddKeys>(text_under("say \"hi\"")),
              R"x(type_mismatch at field("say \"hi\""), offset 10)x" + tail);
    EXPECT_EQ(line_of<OddKeys>(text_under("a b")),
              R"x(type_mismatch at field("a b"), offset 5)x" + tail);
    EXPECT_EQ(line_of<OddKeys>(text_under("1st")),
              R"x(type_mismatch at field("1st"), offset 5)x" + tail);
    EXPECT_EQ(line_of<OddKeys>(text_under("")),
              R"x(type_mismatch at field(""), offset 2)x" + tail);
    EXPECT_EQ(line_of<OddKeys>(text_under("back\\slash")),
              R"x(type_mismatch at field("back\\slash"), offset 12)x" + tail);
    EXPECT_EQ(line_of<OddKeys>(text_under("Plain_key-2")),
              "type_mismatch at Plain_key-2, offset 13" + tail);
}

TEST(FormatError, ControlCharactersInKeysAreEscaped) {
    const std::string tail = ": expected an unsigned integer, got a text string";
    EXPECT_EQ(line_of<ControlKeys>(text_under("v\nx")),
              R"x(type_mismatch at field("v\nx"), offset 5)x" + tail);
    EXPECT_EQ(line_of<ControlKeys>(text_under("tab\tkey")),
              R"x(type_mismatch at field("tab\tkey"), offset 9)x" + tail);
    EXPECT_EQ(line_of<ControlKeys>(text_under("del\x7f")),
              R"x(type_mismatch at field("del\x7f"), offset 6)x" + tail);
    EXPECT_EQ(line_of<ControlKeys>(text_under(std::string_view("nul\0x", 5))),
              R"x(type_mismatch at field("nul\x00x"), offset 7)x" + tail);
}

// The outer eight nodes were shifted while the outer levels were added; each still names its
// field.
TEST(FormatError, TenLevelTreeFromRealInput) {
    EXPECT_EQ(line_of<Node>(ten_level_tree()),
              "type_mismatch at children[0].children[0].children[0].children[0]"
              " ... (3 levels not recorded) ... "
              "[0].children[0].children[0].children[0].name, offset 177: "
              "expected a text string, got an unsigned integer");
}

TEST(FormatError, TrailingDataHasNoPath) {
    const auto input = hex("18 2a 00");
    auto parsed = cbor::parse(input);
    ASSERT_FALSE(parsed.has_value());
    EXPECT_EQ(cbor::format_error(parsed.error()),
              "trailing_data at offset 2: bytes follow the end of the item");
    EXPECT_EQ(line_of<uint64_t>(input),
              "trailing_data at offset 2: bytes follow the end of the item");
}

// A view accessor knows nothing of the levels above it: no path, only the offset.
TEST(FormatError, ManualTraversalHasNoPath) {
    const auto input = hex("a1 01 a1 02 82 0a 61 78");   // {1: {2: [10, "x"]}}
    auto root = cbor::parse(input);
    ASSERT_TRUE(root.has_value());
    auto outer = root->as_map();
    ASSERT_TRUE(outer.has_value());
    auto inner = (*outer->begin()).value.as_map();
    ASSERT_TRUE(inner.has_value());
    auto list = (*inner->begin()).value.as_array();
    ASSERT_TRUE(list.has_value());
    auto it = list->begin();
    ++it;
    auto x = (*it).as_uint();
    ASSERT_FALSE(x.has_value());
    EXPECT_EQ(cbor::format_error(x.error()),
              "type_mismatch at offset 6: expected an unsigned integer, got a text string");
}
