// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// format_error<T>() gives the same line as format_error() (USAGE.md §3.2): the path names come
// from the nodes struct decoding records, so the type is no longer needed. Real decoding errors
// through every kind of mapping, and nodes a custom Codec added by hand.
#include <gtest/gtest.h>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>
#include <cbor-codec/decode.h>
#include <cbor-codec/format_error.h>
#include <cbor-codec/format_error_typed.h>
#include <cbor-codec/struct_mapping.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;
using cbor::PathNode;

namespace {

struct Item {
    uint64_t a = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<3>(&Item::a)); }
};

struct Message {
    std::vector<Item>                 items;
    std::optional<Item>               extra;
    std::tuple<uint64_t, std::string> pair;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<2>(&Message::items), cbor::field<4>(&Message::extra),
                               cbor::field<5>(&Message::pair));
    }
};

struct Doc {
    std::string                                module_id;
    std::map<uint8_t, std::array<uint8_t, 2>> pcrs;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field("module_id", &Doc::module_id),
                               cbor::field("pcrs", &Doc::pcrs));
    }
};

struct Registry {
    std::map<std::string, Item> items;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Registry::items)); }
};

struct Index {
    std::map<std::tuple<uint64_t, uint64_t>, std::vector<Item>> cells;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Index::cells)); }
};

struct Tree {
    uint64_t          value = 0;
    std::vector<Tree> kids;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Tree::value), cbor::field<2>(&Tree::kids));
    }
};

struct Sign1 {
    std::vector<uint8_t> header;
    cbor::Ignore         unprotected;
    std::vector<Item>    items;
    static constexpr auto cbor_elements() {
        return std::make_tuple(cbor::element(&Sign1::header), cbor::element(&Sign1::unprotected),
                               cbor::element(&Sign1::items));
    }
};

// Decodes a Doc through a field-level override: nodes it adds are outside Holder's schema.
struct DocViaOverride {
    static cbor::Result<Doc> decode(cbor::ValueView value) { return cbor::decode<Doc>(value); }
};

struct Holder {
    Doc doc;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Holder::doc, DocViaOverride{}));
    }
};

// What the explicit Codec<Domain> below reads.
struct WireForm {
    int64_t wire_value = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field("wire_value", &WireForm::wire_value));
    }
};

// Has a field table, but the explicit Codec<Domain> below is what decodes it: the nodes under it
// belong to WireForm's table, not to this one.
struct Domain {
    int64_t domain_value = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field("domain_value", &Domain::domain_value));
    }
};

struct HasDomain {
    Domain domain;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&HasDomain::domain));
    }
};

template <typename T>
cbor::Error error_of(const char* input) {
    auto r = cbor::decode<T>(hex(input));
    EXPECT_FALSE(r.has_value());
    return r ? cbor::Error{} : r.error();
}

// format_error<T>(e), after checking that format_error(e) gives the same line.
template <typename T>
std::string typed(const cbor::Error& e) {
    EXPECT_EQ(cbor::format_error<T>(e), cbor::format_error(e));
    return cbor::format_error<T>(e);
}

}  // namespace

template <>
struct cbor::Codec<Domain> {
    static cbor::Result<Domain> decode(cbor::ValueView value) {
        auto wire = cbor::decode<WireForm>(value);
        if (!wire) return cbor::unexpected(wire.error());
        return Domain{wire->wire_value};
    }
};

TEST(FormatErrorTyped, IntegerFieldsAndPositions) {
    const auto e = error_of<Message>("a1 02 81 a1 03 61 78");   // {2: [{3: "x"}]}
    EXPECT_EQ(typed<Message>(e),
              "type_mismatch at field(2)[0].field(3), offset 5: "
              "expected an unsigned integer, got a text string");
}

// An unknown key has no node: the path ends at the struct holding it.
TEST(FormatErrorTyped, AnUnknownFieldEndsAtItsStruct) {
    const auto e = error_of<Message>("a1 02 81 a2 03 01 09 00");   // {2: [{3: 1, 9: 0}]}
    EXPECT_EQ(typed<Message>(e),
              "unknown_field at field(2)[0], offset 6: a field the type does not declare");
}

TEST(FormatErrorTyped, OptionalsAndTuples) {
    EXPECT_EQ(typed<Message>(error_of<Message>("a2 02 80 04 a0")),
              "missing_field at field(4).field(3), offset 4: a required field is missing");
    EXPECT_EQ(typed<Message>(error_of<Message>("a2 02 80 05 82 01 02")),
              "type_mismatch at field(5)[1], offset 6: "
              "expected a text string, got an unsigned integer");
}

TEST(FormatErrorTyped, TextFieldsShowTheirKey) {
    // {"module_id": "m", "pcrs": {3: h'01'}}: the PCR has the wrong length.
    const auto e = error_of<Doc>("a2 69 6d 6f 64 75 6c 65 5f 69 64 61 6d 64 70 63 72 73 a1 03 41 01");
    EXPECT_EQ(typed<Doc>(e),
              "length_mismatch at pcrs.entry(0).value, offset 20: "
              "the length does not match the type");

    EXPECT_EQ(typed<Doc>(error_of<Doc>("a1 64 70 63 72 73 a0")),
              "missing_field at module_id, offset 0: a required field is missing");
}

// A map entry shows as entry(N): its key is input data, recorded nowhere.
TEST(FormatErrorTyped, AMapEntryNeverShowsItsKey) {
    const auto e = error_of<Registry>("a1 01 a1 66 73 65 63 72 65 74 a1 03 61 78");   // {1: {"secret": {3: "x"}}}
    const std::string line = typed<Registry>(e);
    EXPECT_EQ(line,
              "type_mismatch at field(1).entry(0).value.field(3), offset 12: "
              "expected an unsigned integer, got a text string");
    EXPECT_EQ(line.find("secret"), std::string::npos);
}

// The key and the value of an entry are told apart, and the entry's position is given.
TEST(FormatErrorTyped, AMapKeyAndAMapValueAreToldApart) {
    const auto key = error_of<Index>("a1 01 a1 82 01 61 78 80");   // {1: {[1, "x"]: []}}
    EXPECT_EQ(typed<Index>(key),
              "type_mismatch at field(1).entry(0).key[1], offset 5: "
              "expected an unsigned integer, got a text string");

    const auto value = error_of<Index>("a1 01 a1 82 01 02 81 a1 03 61 78");   // {1: {[1, 2]: [{3: "x"}]}}
    EXPECT_EQ(typed<Index>(value),
              "type_mismatch at field(1).entry(0).value[0].field(3), offset 9: "
              "expected an unsigned integer, got a text string");

    const auto twice = error_of<Index>("a1 01 a2 82 01 02 80 82 01 02 80");   // the same key twice
    EXPECT_EQ(typed<Index>(twice),
              "duplicate_key at field(1).entry(1).key, offset 7: a map key appears more than once");
}

TEST(FormatErrorTyped, Elements) {
    // [h'', {}, [{3: -1}]]
    const auto e = error_of<Sign1>("83 40 a0 81 a1 03 20");
    EXPECT_EQ(typed<Sign1>(e),
              "type_mismatch at [2][0].field(3), offset 6: "
              "expected an unsigned integer, got a negative integer");
}

// Struct decoding names its text keys itself, so a struct decoded inside a field-level override
// still shows its key.
TEST(FormatErrorTyped, InsideAnOverrideKeysAreNamed) {
    const auto e = error_of<Holder>("a1 01 a1 64 70 63 72 73 a0");   // {1: {"pcrs": {}}}
    EXPECT_EQ(typed<Holder>(e),
              "missing_field at field(1).module_id, offset 2: a required field is missing");
}

// An explicit Codec takes precedence over the type's own table: the key shown is the one of the
// table that decoded the input (WireForm's), not Domain's.
TEST(FormatErrorTyped, BelowAnExplicitCodecTheDecodingTableNamesTheKey) {
    const auto e = error_of<Domain>("a0");   // {}: Codec<Domain> misses WireForm's "wire_value"
    EXPECT_EQ(typed<Domain>(e),
              "missing_field at wire_value, offset 0: a required field is missing");

    const auto nested = error_of<HasDomain>("a1 01 a0");   // {1: {}}
    EXPECT_EQ(typed<HasDomain>(nested),
              "missing_field at field(1).wire_value, offset 2: a required field is missing");
}

// Nodes a custom Codec adds by hand print as recorded, whatever T's schema says.
TEST(FormatErrorTyped, HandAddedNodesPrintAsRecorded) {
    cbor::Error e{cbor::ErrorCode::invalid_value, 9};
    e.push_outer({PathNode::Kind::text_key, 1});
    e.push_outer({PathNode::Kind::array_index, 0});
    e.push_outer({PathNode::Kind::integer_key, 7});   // Message has no field 7
    EXPECT_EQ(typed<Message>(e),
              "invalid_value at field(7)[0].text_field(1), offset 9: "
              "the value is not one the type accepts");

    cbor::Error leaf{cbor::ErrorCode::invalid_value, 0};
    leaf.push_outer({PathNode::Kind::array_index, 1});
    leaf.push_outer({PathNode::Kind::map_value, 0});
    EXPECT_EQ(typed<uint64_t>(leaf),
              "invalid_value at entry(0).value[1], offset 0: "
              "the value is not one the type accepts");
}

// Nodes of the wrong kind for T's levels print as recorded too: the type is not consulted.
TEST(FormatErrorTyped, NodesNeedNotMatchTheType) {
    cbor::Error in_vector{cbor::ErrorCode::invalid_value, 0};
    in_vector.push_outer({PathNode::Kind::integer_key, 7});   // a key where an index belongs
    in_vector.push_outer({PathNode::Kind::integer_key, 2});   // Message's vector field
    EXPECT_EQ(typed<Message>(in_vector),
              "invalid_value at field(2).field(7), offset 0: "
              "the value is not one the type accepts");

    // A hand-added text_key node has no name, even where T's table has one at that position.
    cbor::Error in_map{cbor::ErrorCode::invalid_value, 0};
    in_map.push_outer({PathNode::Kind::array_index, 3});        // an index where an entry belongs
    in_map.push_outer({PathNode::Kind::text_key, 1});           // Doc's std::map field
    EXPECT_EQ(typed<Doc>(in_map),
              "invalid_value at text_field(1)[3], offset 0: the value is not one the type accepts");

    cbor::Error past_tuple{cbor::ErrorCode::invalid_value, 0};
    past_tuple.push_outer({PathNode::Kind::array_index, 5});   // the tuple has two positions
    past_tuple.push_outer({PathNode::Kind::integer_key, 5});
    EXPECT_EQ(typed<Message>(past_tuple),
              "invalid_value at field(5)[5], offset 0: the value is not one the type accepts");
}

TEST(FormatErrorTyped, NoPathOnlyTheOffset) {
    EXPECT_EQ(typed<Message>(error_of<Message>("80")),
              "type_mismatch at offset 0: expected a map, got an array");
}

TEST(FormatErrorTyped, TruncatedPathCountsTheLevelsLeftOut) {
    cbor::Error e{cbor::ErrorCode::integer_overflow, 0};
    for (int i = 0; i < 17; ++i) e.push_outer({PathNode::Kind::array_index, 0});
    EXPECT_EQ(typed<std::vector<std::vector<std::vector<int>>>>(e),
              "integer_overflow at [0][0][0][0][0][0][0][0] ... (1 level not recorded) ... "
              "[0][0][0][0][0][0][0][0], offset 0: the integer does not fit the target type");
}

TEST(FormatErrorTyped, ADeepPathKeepsEveryNode) {
    // {2: [{2: [{2: [{2: [{2: [{1: "x"}]}]}]}]}]}: eleven nodes, all kept.
    const auto e = error_of<Tree>("a1 02 81 a1 02 81 a1 02 81 a1 02 81 a1 02 81 a1 01 61 78");
    EXPECT_EQ(typed<Tree>(e),
              "type_mismatch at field(2)[0].field(2)[0].field(2)[0].field(2)[0].field(2)[0]"
              ".field(1), offset 17: expected an unsigned integer, got a text string");
}
