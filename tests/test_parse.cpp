// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <array>
#include <cstddef>
#include <type_traits>
#include <utility>
#include <vector>
#include <cbor-codec/parse.h>
#include "hex.h"

namespace cbor = safeheron::cbor;

// The build's nesting limit (CMake option CBOR_CODEC_MAX_NESTING).
constexpr std::size_t kMaxNesting = CBOR_CODEC_MAX_NESTING;

// parse() must reject rvalue containers (the view would dangle) but accept lvalues and the
// library's own views, ByteView and MutableByteView.
template <typename T, typename = void>
struct can_parse : std::false_type {};
template <typename T>
struct can_parse<T, std::void_t<decltype(cbor::parse(std::declval<T>()))>> : std::true_type {};

static_assert(can_parse<std::vector<uint8_t>&>::value);
static_assert(can_parse<const std::vector<uint8_t>&>::value);
static_assert(can_parse<cbor::ByteView>::value);
static_assert(can_parse<cbor::MutableByteView>::value);
static_assert(!can_parse<std::vector<uint8_t>>::value);
static_assert(!can_parse<std::array<uint8_t, 4>>::value);
// C arrays alike: lvalues convert, temporaries (Bytes{...} with an alias) are rejected.
static_assert(can_parse<uint8_t (&)[2]>::value && can_parse<const uint8_t (&)[2]>::value);
static_assert(!can_parse<uint8_t[2]>::value && !can_parse<const uint8_t[2]>::value);
// std::byte containers are not byte views at all: rejected alike as rvalues and lvalues.
static_assert(!can_parse<std::vector<std::byte>>::value && !can_parse<std::vector<std::byte>&>::value);

TEST(Parse, UnsignedInteger) {
    auto in = hex("18 2a");
    auto r = cbor::parse(in);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->type(), cbor::ItemType::unsigned_int);
    EXPECT_EQ(r->offset(), 0u);
}

TEST(Parse, TypesAreClassified) {
    struct Case { const char* hex; cbor::ItemType type; };
    const Case cases[] = {
        {"00", cbor::ItemType::unsigned_int},
        {"20", cbor::ItemType::negative_int},
        {"43 01 02 03", cbor::ItemType::byte_string},
        {"61 61", cbor::ItemType::text_string},
        {"80", cbor::ItemType::array},
        {"a0", cbor::ItemType::map},
        {"c1 00", cbor::ItemType::tag},
        {"f4", cbor::ItemType::boolean},
        {"f5", cbor::ItemType::boolean},
        {"f6", cbor::ItemType::null},
        {"f7", cbor::ItemType::undefined},
        {"f0", cbor::ItemType::simple},
        {"f9 3c 00", cbor::ItemType::float16},
        {"fa 3f 80 00 00", cbor::ItemType::float32},
        {"fb 3f f0 00 00 00 00 00 00", cbor::ItemType::float64},
    };
    for (const auto& c : cases) {
        auto in = hex(c.hex);
        auto r = cbor::parse(in);
        ASSERT_TRUE(r.has_value()) << c.hex;
        EXPECT_EQ(r->type(), c.type) << c.hex;
    }
}

TEST(Parse, NullAndUndefinedAreDistinct) {
    auto n = hex("f6");
    auto u = hex("f7");
    auto rn = cbor::parse(n);
    auto ru = cbor::parse(u);
    ASSERT_TRUE(rn.has_value());
    ASSERT_TRUE(ru.has_value());
    EXPECT_TRUE(rn->is_null());
    EXPECT_FALSE(rn->is_undefined());
    EXPECT_TRUE(ru->is_undefined());
    EXPECT_FALSE(ru->is_null());
}

TEST(Parse, EmptyInputIsTruncated) {
    std::vector<uint8_t> empty;
    auto r = cbor::parse(empty);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::truncated);

    auto r2 = cbor::parse(cbor::ByteView{});   // data() may be nullptr
    ASSERT_FALSE(r2.has_value());
    EXPECT_EQ(r2.error().code, cbor::ErrorCode::truncated);
}

TEST(Parse, EntryValidationRejects) {
    struct Case { const char* hex; cbor::ErrorCode code; };
    const Case cases[] = {
        {"82 01", cbor::ErrorCode::truncated},            // array of 2 with one element
        {"01 02", cbor::ErrorCode::trailing_data},        // two top-level items
        {"62 ff fe", cbor::ErrorCode::invalid_utf8},      // text string with invalid UTF-8
        {"1c", cbor::ErrorCode::malformed},               // reserved additional info 28
        {"63 ed a0 80", cbor::ErrorCode::invalid_utf8},      // UTF-8 encoded surrogate U+D800
        {"62 c0 80", cbor::ErrorCode::invalid_utf8},         // overlong encoding of U+0000
        {"64 f4 90 80 80", cbor::ErrorCode::invalid_utf8},   // U+110000, above U+10FFFF
        // Ill-formed indefinite-length encodings: well-formed indefinite-length items now pass
        // parse() (see test_indefinite_length.cpp), but these are still malformed or truncated.
        {"9f 01", cbor::ErrorCode::truncated},               // indefinite array missing its break
        {"bf 01 ff", cbor::ErrorCode::malformed},            // break where a map value is expected
        {"5f 61 61 ff", cbor::ErrorCode::malformed},         // text chunk inside a byte string
        {"5f 5f ff ff", cbor::ErrorCode::malformed},         // indefinite chunk inside an indefinite string
        {"7f 62 ff fe ff", cbor::ErrorCode::invalid_utf8},   // bad UTF-8 inside a chunk
        {"ff", cbor::ErrorCode::malformed},                  // stray break
        {"82 01 ff", cbor::ErrorCode::malformed},            // break inside a definite array
    };
    for (const auto& c : cases) {
        auto in = hex(c.hex);
        auto r = cbor::parse(in);
        ASSERT_FALSE(r.has_value()) << c.hex;
        EXPECT_EQ(r.error().code, c.code) << c.hex << " native=" << r.error().native;
        EXPECT_NE(r.error().native, 0) << c.hex;
    }
}

TEST(Parse, NestingBeyondEngineLimitIsRejected) {
    // Nested single-element arrays around 0, twice as deep as the limit.
    std::vector<uint8_t> deep(2 * kMaxNesting, 0x81);
    deep.push_back(0x00);
    auto r = cbor::parse(deep);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::nesting_too_deep);

    // Half the limit is fine.
    std::vector<uint8_t> ok(kMaxNesting / 2, 0x81);
    ok.push_back(0x00);
    EXPECT_TRUE(cbor::parse(ok).has_value());
}

TEST(Parse, ViewOutlivesNothingButTheBuffer) {
    // The view is a value: copying it and dropping the original Result keeps it usable.
    auto in = hex("18 2a");
    cbor::ValueView v = *cbor::parse(in);
    EXPECT_EQ(v.type(), cbor::ItemType::unsigned_int);
    cbor::ValueView copy = v;
    EXPECT_EQ(copy.type(), cbor::ItemType::unsigned_int);
    EXPECT_EQ(copy.offset(), 0u);
}

// The invariant behind self-contained views: every Cursor's SfhCborValue points at that Cursor's
// own SfhCborParser, however the view was obtained. The accessors tested above never dereference
// the parser pointer, so this checks it directly.
static bool bound_to_own_parser(const cbor::ValueView& v) {
    const cbor::detail::Cursor& c = cbor::detail::Access::cursor(v);
    return c.value.parser == &c.parser;
}

TEST(Parse, CursorStaysBoundToItsOwnParser) {
    auto in = hex("82 01 02");
    auto r = cbor::parse(in);
    ASSERT_TRUE(r.has_value());
    EXPECT_TRUE(bound_to_own_parser(*r));

    cbor::ValueView copy = *r;
    EXPECT_TRUE(bound_to_own_parser(copy));

    cbor::ValueView assigned = copy;
    assigned = *r;
    EXPECT_TRUE(bound_to_own_parser(assigned));

    const cbor::ValueView& alias = assigned;   // self-assignment through an alias
    assigned = alias;
    EXPECT_TRUE(bound_to_own_parser(assigned));

    cbor::ValueView moved = std::move(copy);
    EXPECT_TRUE(bound_to_own_parser(moved));

    cbor::Result<cbor::ValueView> r_copy = r;
    ASSERT_TRUE(r_copy.has_value());
    EXPECT_TRUE(bound_to_own_parser(*r_copy));
    cbor::Result<cbor::ValueView> r_moved = std::move(r_copy);
    ASSERT_TRUE(r_moved.has_value());
    EXPECT_TRUE(bound_to_own_parser(*r_moved));

    cbor::detail::Cursor fresh;
    EXPECT_EQ(fresh.value.parser, &fresh.parser);
}

// sfh_cbor_value_validate reports no position (it walks an internal copy), so parse() locates the
// error with a second walk on the failure path. Expected offsets were measured against TinyCBOR
// v7.0; the rule is: first byte of the offending item, or the position where the next item was
// expected (possibly the end of input).
TEST(Parse, ErrorOffsetPointsAtTheProblem) {
    struct Case { const char* hex; cbor::ErrorCode code; size_t offset; };
    const Case cases[] = {
        {"81 62 ff fe", cbor::ErrorCode::invalid_utf8, 1},                   // ["\xff\xfe"]
        {"83 01 02 a1 61 61 62 ff fe", cbor::ErrorCode::invalid_utf8, 6},    // [1, 2, {"a": "\xff\xfe"}]
        {"9f 01", cbor::ErrorCode::truncated, 2},                            // indefinite array missing its break
        {"bf 01 ff", cbor::ErrorCode::malformed, 2},                         // break where a map value is expected
        {"5f 61 61 ff", cbor::ErrorCode::malformed, 0},                      // text chunk inside a byte string
        {"7f 62 ff fe ff", cbor::ErrorCode::invalid_utf8, 0},                // bad UTF-8 inside a chunk
        {"82 5f 41 01 ff 1c", cbor::ErrorCode::malformed, 5},                // error after an indefinite string is located after it
        {"9f 01 1c ff", cbor::ErrorCode::malformed, 2},                      // error inside an indefinite array
        {"82 01 ff", cbor::ErrorCode::malformed, 2},                         // break inside a definite array
        {"82 01 1c", cbor::ErrorCode::malformed, 2},                         // bad header where the 2nd element starts
        {"f8 1f", cbor::ErrorCode::malformed, 0},                            // simple value < 32 in the long form
        {"82 01", cbor::ErrorCode::truncated, 2},                            // 2nd element expected at end of input
        {"a2 01 02 03", cbor::ErrorCode::truncated, 4},                      // 2nd value expected at end of input
        {"82 80", cbor::ErrorCode::truncated, 2},
        {"62 61", cbor::ErrorCode::truncated, 0},                            // text of 2 with 1 payload byte
        {"42 01", cbor::ErrorCode::truncated, 0},                            // bytes of 2 with 1 payload byte
        {"18", cbor::ErrorCode::truncated, 0},                               // incomplete header
        {"01 02", cbor::ErrorCode::trailing_data, 1},
        {"82 01 02 03", cbor::ErrorCode::trailing_data, 3},
        {"c1 c1 1c", cbor::ErrorCode::malformed, 2},                         // under a tag chain
        {"c1 82 01", cbor::ErrorCode::truncated, 3},
        {"9b ff ff ff ff ff ff ff ff", cbor::ErrorCode::malformed, 0},       // count beyond the engine's 32-bit limit
        {"82 01 9b ff ff ff ff ff ff ff ff", cbor::ErrorCode::malformed, 2}, // same, nested
        {"9a ff ff ff ff", cbor::ErrorCode::malformed, 0},                   // count UINT32_MAX: the engine's unknown-length marker
        {"82 01 9a ff ff ff ff", cbor::ErrorCode::malformed, 2},             // same, nested
        {"a1 61 61", cbor::ErrorCode::truncated, 3},        // {"a": <missing>}: value expected after the key
        {"82 61 61 1c", cbor::ErrorCode::malformed, 3},     // bad header right after a string
        {"82 41 00", cbor::ErrorCode::truncated, 3},        // 2nd element expected after a byte string
        {"82 62 61", cbor::ErrorCode::truncated, 1},        // the string's own payload is short
    };
    for (const auto& c : cases) {
        auto in = hex(c.hex);
        auto r = cbor::parse(in);
        ASSERT_FALSE(r.has_value()) << c.hex;
        EXPECT_EQ(r.error().code, c.code) << c.hex;
        EXPECT_EQ(r.error().offset, c.offset) << c.hex;
    }
}

// TinyCBOR rejects the container or tag at depth kMaxNesting (the build sets its
// SFH_CBOR_PARSER_MAX_RECURSIONS). The locator mirrors that limit; this test pins both the engine's
// limit and the reported offset, and fails loudly if the two drift apart.
TEST(Parse, NestingLimitAndItsOffset) {
    std::vector<uint8_t> ok(kMaxNesting - 1, 0x81);
    ok.push_back(0x00);
    EXPECT_TRUE(cbor::parse(ok).has_value());

    std::vector<uint8_t> bad(kMaxNesting, 0x81);
    bad.push_back(0x00);
    auto r = cbor::parse(bad);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::nesting_too_deep);
    EXPECT_EQ(r.error().offset, kMaxNesting - 1);

    std::vector<uint8_t> tags(kMaxNesting, 0xc1);   // tags consume nesting depth as well
    tags.push_back(0x00);
    auto t = cbor::parse(tags);
    ASSERT_FALSE(t.has_value());
    EXPECT_EQ(t.error().code, cbor::ErrorCode::nesting_too_deep);
    EXPECT_EQ(t.error().offset, kMaxNesting - 1);
}

TEST(Parse, IndefiniteNestingHasTheSameLimit) {
    // 9f = indefinite array; 00 = 0; ff = break
    // kMaxNesting - 1 indefinite arrays nested pass; kMaxNesting fail with nesting_too_deep at
    // offset kMaxNesting - 1
    std::vector<uint8_t> ok(kMaxNesting - 1, 0x9f);
    ok.push_back(0x00);
    std::vector<uint8_t> ok_breaks(kMaxNesting - 1, 0xff);
    ok.insert(ok.end(), ok_breaks.begin(), ok_breaks.end());
    EXPECT_TRUE(cbor::parse(ok).has_value());

    std::vector<uint8_t> bad(kMaxNesting, 0x9f);
    bad.push_back(0x00);
    std::vector<uint8_t> bad_breaks(kMaxNesting, 0xff);
    bad.insert(bad.end(), bad_breaks.begin(), bad_breaks.end());
    auto r = cbor::parse(bad);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::nesting_too_deep);
    EXPECT_EQ(r.error().offset, kMaxNesting - 1);
}

// The item reported for nesting_too_deep is the container or tag that reaches kMaxNesting,
// wherever it sits: a map value, a map key, a later array element, inside a tag chain.
TEST(Parse, NestingErrorPointsAtTheItemThatGoesTooDeep) {
    struct Case {
        std::vector<uint8_t> tail;   // after kMaxNesting - 2 nested arrays
        std::size_t          at;     // offset of the offending item within `tail`
    };
    const Case cases[] = {
        {{0xa1, 0x00, 0x81, 0x00}, 2},   // {0: [0]}: the value array
        {{0xa1, 0x81, 0x00, 0x00}, 1},   // {[0]: 0}: the key array
        {{0x82, 0x00, 0x81, 0x00}, 2},   // [0, [0]]: the second element
        {{0xc1, 0xc2, 0x00}, 1},         // 1(2(0)): the second tag
    };
    for (const auto& c : cases) {
        std::vector<uint8_t> in(kMaxNesting - 2, 0x81);
        in.insert(in.end(), c.tail.begin(), c.tail.end());
        auto r = cbor::parse(in);
        ASSERT_FALSE(r.has_value()) << to_hex(c.tail);
        EXPECT_EQ(r.error().code, cbor::ErrorCode::nesting_too_deep) << to_hex(c.tail);
        EXPECT_EQ(r.error().offset, kMaxNesting - 2 + c.at) << to_hex(c.tail);
    }
}

// A view with a null pointer and a non-zero size breaks ByteView's precondition. parse() reports
// it as invalid_view at offset 0 instead of handing address 0 to TinyCBOR.
TEST(Parse, NullPointerWithSizeIsInvalidView) {
    auto r = cbor::parse(cbor::ByteView(static_cast<const uint8_t*>(nullptr), 4));
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::invalid_view);
    EXPECT_EQ(r.error().offset, 0u);
}
