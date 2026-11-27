// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Struct mapping with cbor_elements(): struct <-> array by position, and cbor::Ignore
// (USAGE.md §5.1 "Element Tables (Arrays)").
#include <gtest/gtest.h>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <cbor-codec/decode.h>
#include <cbor-codec/encode.h>
#include <cbor-codec/struct_mapping.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;
using cbor::PathNode;
using cbor::detail::has_codec_decode_v;
using cbor::detail::has_codec_encode_v;

namespace {

struct Pair {
    uint64_t    id = 0;
    std::string name;
    static constexpr auto cbor_elements() {
        return std::make_tuple(cbor::element(&Pair::id), cbor::element(&Pair::name));
    }
};

struct Optionals {
    std::optional<uint64_t> plain;
    std::optional<uint64_t> nullable;
    static constexpr auto cbor_elements() {
        return std::make_tuple(cbor::element(&Optionals::plain),
                               cbor::element(&Optionals::nullable, cbor::nullable));
    }
};

// A uint64_t written doubled on the wire: an element-level override.
struct Doubled {
    static cbor::Result<void> encode(cbor::Encoder& encoder, const uint64_t& value) {
        return encoder.encode_uint(value * 2);
    }
    static cbor::Result<uint64_t> decode(cbor::ValueView value) {
        auto n = value.as_uint();
        if (!n) return cbor::unexpected(n.error());
        if (*n % 2 != 0) return cbor::fail(cbor::ErrorCode::invalid_value, value.offset());
        return *n / 2;
    }
};

struct WithOverride {
    uint64_t half = 0;
    static constexpr auto cbor_elements() {
        return std::make_tuple(cbor::element(&WithOverride::half, Doubled{}));
    }
};

struct Envelope {
    std::vector<uint8_t> header;
    cbor::Ignore         skipped;
    std::vector<uint8_t> body;
    static constexpr auto cbor_elements() {
        return std::make_tuple(cbor::element(&Envelope::header), cbor::element(&Envelope::skipped),
                               cbor::element(&Envelope::body));
    }
};

struct Node {
    uint64_t          value = 0;
    std::vector<Node> kids;
    static constexpr auto cbor_elements() {
        return std::make_tuple(cbor::element(&Node::value), cbor::element(&Node::kids));
    }
};

struct Labeled {
    Pair pair;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Labeled::pair)); }
};

template <typename T>
std::string encoded(const T& value) {
    auto bytes = cbor::encode(value);
    return bytes ? to_hex(*bytes) : outcome(bytes);
}

std::string path_of(const cbor::Error& e) {
    std::string out;
    for (std::size_t i = 0; i < e.path.size; ++i) {
        if (i > 0) out += ' ';
        switch (e.path.nodes[i].kind) {
        case PathNode::Kind::integer_key: out += 'k'; break;
        case PathNode::Kind::array_index: out += 'i'; break;
        case PathNode::Kind::text_field_index: out += 't'; break;
        case PathNode::Kind::map_value: out += "mv"; continue;   // has no value
        case PathNode::Kind::map_key: out += "mk"; continue;     // has no value
        }
        out += std::to_string(e.path.nodes[i].value);
    }
    return out;
}

}  // namespace

static_assert(!has_codec_encode_v<cbor::Ignore> && has_codec_decode_v<cbor::Ignore>);

TEST(StructElements, EncodesByPosition) {
    EXPECT_EQ(encoded(Pair{42, "alice"}), "82 18 2a 65 61 6c 69 63 65");
    EXPECT_EQ(encoded(Labeled{{1, "a"}}), "a1 01 82 01 61 61");
    auto p = cbor::decode<Pair>(hex("82 18 2a 65 61 6c 69 63 65"));
    ASSERT_EQ(outcome(p), "ok");
    EXPECT_EQ(p->id, 42u);
    EXPECT_EQ(p->name, "alice");
}

TEST(StructElements, LengthMustMatchBeforeAnyElementIsRead) {
    const auto shorter = hex("81 61 78");   // its only element would be a type mismatch
    auto r = cbor::decode<Pair>(shorter);
    ASSERT_EQ(outcome(r), "length_mismatch");
    EXPECT_EQ(r.error().offset, 0u);
    EXPECT_EQ(path_of(r.error()), "");
    EXPECT_EQ(outcome(cbor::decode<Pair>(hex("83 01 61 61 01"))), "length_mismatch");
}

TEST(StructElements, ElementErrorsCarryTheirPosition) {
    auto r = cbor::decode<Pair>(hex("82 18 2a 01"));
    ASSERT_EQ(outcome(r), "type_mismatch");
    EXPECT_EQ(r.error().offset, 3u);
    EXPECT_EQ(path_of(r.error()), "i1");

    auto nested = cbor::decode<Labeled>(hex("a1 01 82 61 78 61 61"));
    ASSERT_EQ(outcome(nested), "type_mismatch");
    EXPECT_EQ(path_of(nested.error()), "k1 i0");

    auto m = cbor::decode<Pair>(hex("a0"));
    ASSERT_EQ(outcome(m), "type_mismatch");
    EXPECT_EQ(m.error().expected, cbor::ItemType::array);
    EXPECT_EQ(m.error().actual, cbor::ItemType::map);
    EXPECT_EQ(outcome(cbor::decode<Pair>(hex("9f 01 61 61 ff"))), "unsupported_indefinite_length");
}

TEST(StructElements, AnOptionalElementCannotBeAbsent) {
    EXPECT_EQ(encoded(Optionals{1, 2}), "82 01 02");
    EXPECT_EQ(encoded(Optionals{std::nullopt, 2}), "invalid_value");   // no "absent" for a position
    EXPECT_EQ(encoded(Optionals{1, std::nullopt}), "82 01 f6");         // nullable writes null

    auto n = cbor::decode<Optionals>(hex("82 01 f6"));
    ASSERT_EQ(outcome(n), "ok");
    EXPECT_EQ(n->plain, std::optional<uint64_t>(1));
    EXPECT_FALSE(n->nullable);

    auto plain_null = cbor::decode<Optionals>(hex("82 f6 01"));
    ASSERT_EQ(outcome(plain_null), "type_mismatch");
    EXPECT_EQ(path_of(plain_null.error()), "i0");
}

TEST(StructElements, ElementOverride) {
    EXPECT_EQ(encoded(WithOverride{21}), "81 18 2a");
    auto w = cbor::decode<WithOverride>(hex("81 18 2a"));
    ASSERT_EQ(outcome(w), "ok");
    EXPECT_EQ(w->half, 21u);
    auto odd = cbor::decode<WithOverride>(hex("81 03"));
    ASSERT_EQ(outcome(odd), "invalid_value");
    EXPECT_EQ(path_of(odd.error()), "i0");
}

TEST(StructElements, IgnoreSkipsExactlyOneLogicalItem) {
    // [h'01', {1: [_ 1, 2], "t": 1(2(3))}, h'02']: the skipped map holds an indefinite-length
    // array and a tag chain; neither is read.
    auto e = cbor::decode<Envelope>(hex("83 41 01 a2 01 9f 01 02 ff 61 74 c1 c2 03 41 02"));
    ASSERT_EQ(outcome(e), "ok");
    EXPECT_EQ(to_hex(e->header), "01");
    EXPECT_EQ(to_hex(e->body), "02");

    auto tagged = cbor::decode<Envelope>(hex("83 41 01 c1 c2 f9 3c 00 41 02"));
    ASSERT_EQ(outcome(tagged), "ok");
    EXPECT_EQ(to_hex(tagged->body), "02");

    EXPECT_EQ(outcome(cbor::decode<cbor::Ignore>(hex("bf 01 02 ff"))), "ok");
    // Ignore takes one position: the array length still counts it.
    EXPECT_EQ(outcome(cbor::decode<Envelope>(hex("82 41 01 41 02"))), "length_mismatch");
}

TEST(StructElements, RecursiveTypes) {
    const Node tree{1, {Node{2, {}}, Node{3, {Node{4, {}}}}}};
    auto bytes = cbor::encode(tree);
    ASSERT_EQ(outcome(bytes), "ok");
    EXPECT_EQ(to_hex(*bytes), "82 01 82 82 02 80 82 03 81 82 04 80");
    auto back = cbor::decode<Node>(*bytes);
    ASSERT_EQ(outcome(back), "ok");
    EXPECT_EQ(back->kids[1].kids[0].value, 4u);

    auto bad = cbor::decode<Node>(hex("82 01 81 82 02 81 82 61 78 80"));
    ASSERT_EQ(outcome(bad), "type_mismatch");
    EXPECT_EQ(path_of(bad.error()), "i1 i0 i1 i0 i0");
}
