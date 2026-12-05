// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Struct mapping with cbor_fields(): struct <-> map (USAGE.md §5.1 "Field Tables (Maps)", §5.2, §5.4).
#include <gtest/gtest.h>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>
#include <cbor-codec/decode.h>
#include <cbor-codec/encode.h>
#include <cbor-codec/struct_mapping.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;
using cbor::PathNode;

namespace {

struct Profile {
    uint64_t                   id = 0;
    std::string                name;
    std::optional<uint64_t>    age;
    std::optional<std::string> note;

    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Profile::id),
                               cbor::field<2>(&Profile::name),
                               cbor::field<3>(&Profile::age),
                               cbor::field<-1>(&Profile::note, cbor::nullable));
    }
};

// Profile's first two fields, with unknown keys allowed.
struct LenientProfile {
    uint64_t    id = 0;
    std::string name;

    static constexpr auto cbor_fields() {
        return cbor::allow_unknown_fields(std::make_tuple(cbor::field<1>(&LenientProfile::id),
                                                          cbor::field<2>(&LenientProfile::name)));
    }
};

struct TextKeyed {
    std::string             id;
    std::optional<uint64_t> ts;

    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field("id", &TextKeyed::id),
                               cbor::field("ts", &TextKeyed::ts));
    }
};

struct LenientText {
    std::string id;
    static constexpr auto cbor_fields() {
        return cbor::allow_unknown_fields(std::make_tuple(cbor::field("id", &LenientText::id)));
    }
};

// Optional members carrying default member initializers: absence still means nullopt.
struct Defaulted {
    uint64_t                id = 0;
    std::optional<uint64_t> expiry = 3600;
    std::optional<uint64_t> limit = 10;

    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Defaulted::id),
                               cbor::field<2>(&Defaulted::expiry),
                               cbor::field<3>(&Defaulted::limit, cbor::nullable));
    }
};

// An int written as decimal text: a field-specific wire form for a type that has its own Codec.
struct DecimalText {
    static cbor::Result<void> encode(cbor::Encoder& encoder, const int& value) {
        return encoder.encode_text(std::to_string(value));
    }
    static cbor::Result<int> decode(cbor::ValueView value) {
        auto text = value.as_text_view();
        if (!text) return cbor::unexpected(text.error());
        int out = 0;
        auto [end, ec] = std::from_chars(text->data(), text->data() + text->size(), out);
        if (ec != std::errc() || end != text->data() + text->size()) {
            return cbor::fail(cbor::ErrorCode::invalid_value, value.offset());
        }
        return out;
    }
};

struct Overridden {
    int                plain = 0;
    int                text  = 0;
    std::optional<int> maybe;

    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Overridden::plain),
                               cbor::field<2>(&Overridden::text, DecimalText{}),
                               cbor::field<3>(&Overridden::maybe, cbor::nullable, DecimalText{}));
    }
};

// Metadata order does not matter.
static_assert(std::is_same_v<decltype(cbor::field<3>(&Overridden::maybe, cbor::nullable, DecimalText{})),
                             decltype(cbor::field<3>(&Overridden::maybe, DecimalText{}, cbor::nullable))>);

struct Item {
    uint64_t a = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<3>(&Item::a)); }
};

struct Message {
    std::vector<Item>   items;
    std::optional<Item> extra;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<2>(&Message::items), cbor::field<4>(&Message::extra));
    }
};

// A key declared as a default-constructed string_view (null data()).
struct NullKeyed {
    uint64_t m = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field(std::string_view{}, &NullKeyed::m));
    }
};

// Text keys, which an error path carries by name.
struct Shape {
    std::string       name;
    std::vector<Item> points;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field("name", &Shape::name),
                               cbor::field("points", &Shape::points));
    }
};

// Allows unknown keys itself; its Item member does not.
struct LenientOuter {
    Item inner;
    static constexpr auto cbor_fields() {
        return cbor::allow_unknown_fields(std::make_tuple(cbor::field<1>(&LenientOuter::inner)));
    }
};

struct Tree {
    uint64_t          value = 0;
    std::vector<Tree> kids;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Tree::value), cbor::field<2>(&Tree::kids));
    }
};

struct Base {
    uint64_t id = 0;
};
struct Derived : Base {
    std::string name;
    static constexpr auto cbor_fields() {   // &Derived::id is a uint64_t Base::*
        return std::make_tuple(cbor::field<1>(&Derived::id), cbor::field<2>(&Derived::name));
    }
};

// A derived type with its own table: the allowance belongs to the base's table, not inherited.
struct LenientBase {
    uint64_t id = 0;
    static constexpr auto cbor_fields() {
        return cbor::allow_unknown_fields(std::make_tuple(cbor::field<1>(&LenientBase::id)));
    }
};
struct StrictDerived : LenientBase {
    std::string name;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&StrictDerived::id), cbor::field<2>(&StrictDerived::name));
    }
};

// A derived type declares its own table; a one-line forward is enough and keeps the base's
// allowance. A type alias is the base type itself.
struct ForwardingDerived : LenientBase {
    static constexpr auto cbor_fields() { return LenientBase::cbor_fields(); }
};
using LenientAlias = LenientBase;

// cbor::Ignore in a field table: a field accepted but not read. Required by default, optional
// when wrapped; any item, null included, counts as present unless the field is nullable.
struct WithKid {
    uint64_t     a = 0;
    cbor::Ignore kid;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&WithKid::a), cbor::field<4>(&WithKid::kid));
    }
};

struct MaybeKid {
    uint64_t                    a = 0;
    std::optional<cbor::Ignore> kid;
    std::optional<cbor::Ignore> note;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&MaybeKid::a), cbor::field<4>(&MaybeKid::kid),
                               cbor::field<5>(&MaybeKid::note, cbor::nullable));
    }
};

class Account {
public:
    Account() = default;
    Account(uint64_t number, std::string owner) : number_(number), owner_(std::move(owner)) {}
    uint64_t number() const { return number_; }
    const std::string& owner() const { return owner_; }

    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Account::number_), cbor::field<2>(&Account::owner_));
    }

private:
    uint64_t    number_ = 0;
    std::string owner_;
};

struct Empty {
    static constexpr auto cbor_fields() { return std::make_tuple(); }
};

template <typename T>
std::string encoded(const T& value) {
    auto bytes = cbor::encode(value);
    return bytes ? to_hex(*bytes) : outcome(bytes);
}

std::string path_of(const cbor::Error& e) {
    std::string out;
    for (std::size_t i = 0; i < e.path.size(); ++i) {
        if (i > 0) out += ' ';
        switch (e.path[i].kind) {
        case PathNode::Kind::integer_key: out += 'k'; break;
        case PathNode::Kind::array_index: out += 'i'; break;
        case PathNode::Kind::text_key: out += 't'; break;
        case PathNode::Kind::map_value: out += "mv"; break;   // the entry's position
        case PathNode::Kind::map_key: out += "mk"; break;     // the entry's position
        }
        out += std::to_string(e.path[i].value);
    }
    return out;
}

}  // namespace

TEST(StructFields, EncodesInTableOrder) {
    // {1: 7, 2: "a"}: absent optional omitted; absent nullable written as null.
    EXPECT_EQ(encoded(Profile{7, "a", std::nullopt, std::nullopt}), "a3 01 07 02 61 61 20 f6");
    EXPECT_EQ(encoded(Profile{7, "a", 30, "x"}), "a4 01 07 02 61 61 03 18 1e 20 61 78");
    EXPECT_EQ(encoded(TextKeyed{"m", 5}), "a2 62 69 64 61 6d 62 74 73 05");
    EXPECT_EQ(encoded(TextKeyed{"m", std::nullopt}), "a1 62 69 64 61 6d");
    EXPECT_EQ(encoded(Empty{}), "a0");
}

TEST(StructFields, EncodingErrorsPropagate) {
    EXPECT_EQ(encoded(Profile{7, "\xff", std::nullopt, std::nullopt}), "invalid_utf8");
}

TEST(StructFields, DecodesInAnyWireOrder) {
    auto p = cbor::decode<Profile>(hex("a2 02 61 61 01 07"));
    ASSERT_EQ(outcome(p), "ok");
    EXPECT_EQ(p->id, 7u);
    EXPECT_EQ(p->name, "a");
    EXPECT_FALSE(p->age);
    EXPECT_FALSE(p->note);
}

TEST(StructFields, RoundTrips) {
    const Profile full{7, "a", 30, "x"};
    auto bytes = cbor::encode(full);
    ASSERT_EQ(outcome(bytes), "ok");
    auto back = cbor::decode<Profile>(*bytes);
    ASSERT_EQ(outcome(back), "ok");
    EXPECT_EQ(back->age, std::optional<uint64_t>(30));
    EXPECT_EQ(back->note, std::optional<std::string>("x"));

    auto d = cbor::decode<Derived>(*cbor::encode(Derived{{9}, "n"}));
    ASSERT_EQ(outcome(d), "ok");
    EXPECT_EQ(d->id, 9u);
    EXPECT_EQ(d->name, "n");

    auto a = cbor::decode<Account>(*cbor::encode(Account{12, "o"}));
    ASSERT_EQ(outcome(a), "ok");
    EXPECT_EQ(a->number(), 12u);
    EXPECT_EQ(a->owner(), "o");

    EXPECT_EQ(outcome(cbor::decode<Empty>(hex("a0"))), "ok");
}

TEST(StructFields, AnUnknownFieldIsAnErrorByDefault) {
    const auto bytes = hex("a3 01 07 09 00 02 61 61");   // {1: 7, 9: 0, 2: "a"}
    auto r = cbor::decode<Profile>(bytes);
    ASSERT_EQ(outcome(r), "unknown_field");
    EXPECT_EQ(r.error().offset, 3u);     // the key 9
    EXPECT_EQ(path_of(r.error()), "");   // the key is input data: no node for it
    // Every key the table cannot match: text in an integer table, an integer beyond int64_t, an
    // integer or a byte string in a text table, anything in an empty table.
    EXPECT_EQ(outcome(cbor::decode<Profile>(hex("a3 01 07 02 61 61 61 6b 01"))), "unknown_field");
    EXPECT_EQ(outcome(cbor::decode<Profile>(hex("a3 01 07 02 61 61 1b ff ff ff ff ff ff ff ff 00"))),
              "unknown_field");
    EXPECT_EQ(outcome(cbor::decode<TextKeyed>(hex("a2 62 69 64 61 6d 01 02"))), "unknown_field");
    EXPECT_EQ(outcome(cbor::decode<TextKeyed>(hex("a2 62 69 64 61 6d 41 00 02"))), "unknown_field");
    EXPECT_EQ(outcome(cbor::decode<Empty>(hex("a1 01 02"))), "unknown_field");
}

TEST(StructFields, AnAbsentOptionalIsEmptyEvenWithADefault) {
    auto absent = cbor::decode<Defaulted>(hex("a1 01 07"));
    ASSERT_EQ(outcome(absent), "ok");
    EXPECT_FALSE(absent->expiry.has_value());
    EXPECT_FALSE(absent->limit.has_value());
    auto present = cbor::decode<Defaulted>(hex("a3 01 07 02 05 03 06"));
    ASSERT_EQ(outcome(present), "ok");
    EXPECT_EQ(present->expiry, 5u);
    EXPECT_EQ(present->limit, 6u);
    // An explicit null is an empty nullable, not the default.
    auto null = cbor::decode<Defaulted>(hex("a2 01 07 03 f6"));
    ASSERT_EQ(outcome(null), "ok");
    EXPECT_FALSE(null->limit.has_value());
}

TEST(StructFields, ErrorsAreReportedInWireOrder) {
    EXPECT_EQ(outcome(cbor::decode<Profile>(hex("a2 09 00 01 61 78"))), "unknown_field");
    EXPECT_EQ(outcome(cbor::decode<Profile>(hex("a2 01 61 78 09 00"))), "type_mismatch");
    EXPECT_EQ(outcome(cbor::decode<Profile>(hex("a1 09 00"))), "unknown_field");   // before missing
}

TEST(StructFields, AllowUnknownFieldsSkipsThem) {
    // {1: 7, 9: 1.0, "k": 1, 2: "a", 10: [_ 1], 2^64-1: 0, 11: 1(2)}
    const auto bytes = hex("a7 01 07 09 f9 3c 00 61 6b 01 02 61 61 0a 9f 01 ff"
                           " 1b ff ff ff ff ff ff ff ff 00 0b c1 02");
    auto p = cbor::decode<LenientProfile>(bytes);
    ASSERT_EQ(outcome(p), "ok");
    EXPECT_EQ(p->id, 7u);
    EXPECT_EQ(p->name, "a");
    // An unknown key may repeat; a declared one may not.
    EXPECT_EQ(outcome(cbor::decode<LenientProfile>(hex("a4 01 07 02 61 61 05 00 05 01"))), "ok");
    EXPECT_EQ(outcome(cbor::decode<LenientProfile>(hex("a3 01 07 02 61 61 01 07"))), "duplicate_field");
    // Encoding is unchanged by the wrapper.
    EXPECT_EQ(encoded(LenientProfile{7, "a"}), "a2 01 07 02 61 61");
}

TEST(StructFields, AllowUnknownFieldsDoesNotSkipAnIndefiniteTextKey) {
    // {_ "id": "m"} with the key in indefinite form: not comparable, so it is no unknown field
    EXPECT_EQ(outcome(cbor::decode<LenientText>(hex("a1 7f 62 69 64 ff 61 6d"))),
              "unsupported_indefinite_length");
}

TEST(StructFields, ATaggedKeyIsUnknownInAnIntegerTable) {
    // {1(1): 0}: the key is a tag, never an integer
    EXPECT_EQ(outcome(cbor::decode<Profile>(hex("a1 c1 01 00"))), "unknown_field");
    EXPECT_EQ(outcome(cbor::decode<LenientProfile>(hex("a3 c1 01 00 01 07 02 61 61"))), "ok");
}

TEST(StructFields, TheAllowanceBelongsToOneTable) {
    EXPECT_EQ(outcome(cbor::decode<LenientBase>(hex("a2 01 07 09 00"))), "ok");
    EXPECT_EQ(outcome(cbor::decode<StrictDerived>(hex("a3 01 07 02 61 61 09 00"))), "unknown_field");

    // {5: 0, 1: {3: 1, 9: 0}}: the outer 5 is skipped, the inner 9 is not.
    auto r = cbor::decode<LenientOuter>(hex("a2 05 00 01 a2 03 01 09 00"));
    ASSERT_EQ(outcome(r), "unknown_field");
    EXPECT_EQ(r.error().offset, 7u);
    EXPECT_EQ(path_of(r.error()), "k1");
}

TEST(StructFields, ADerivedTypeDeclaresItsOwnTable) {
    EXPECT_EQ(encoded(ForwardingDerived{{7}}), "a1 01 07");
    auto forwarded = cbor::decode<ForwardingDerived>(hex("a2 01 07 09 00"));   // allowance kept
    ASSERT_EQ(outcome(forwarded), "ok");
    EXPECT_EQ(forwarded->id, 7u);

    auto alias = cbor::decode<LenientAlias>(hex("a1 01 07"));
    ASSERT_EQ(outcome(alias), "ok");
    EXPECT_EQ(alias->id, 7u);
}

TEST(StructFields, IgnoreAcceptsAFieldWithoutReadingIt) {
    auto missing = cbor::decode<WithKid>(hex("a1 01 07"));
    ASSERT_EQ(outcome(missing), "missing_field");
    EXPECT_EQ(path_of(missing.error()), "k4");
    EXPECT_EQ(outcome(cbor::decode<WithKid>(hex("a2 01 07 04 41 01"))), "ok");
    EXPECT_EQ(outcome(cbor::decode<WithKid>(hex("a2 01 07 04 f6"))), "ok");   // null is present
    EXPECT_EQ(outcome(cbor::decode<WithKid>(hex("a2 01 07 09 00"))), "unknown_field");   // only 4

    auto absent = cbor::decode<MaybeKid>(hex("a1 01 07"));
    ASSERT_EQ(outcome(absent), "ok");
    EXPECT_FALSE(absent->kid);
    auto nulls = cbor::decode<MaybeKid>(hex("a3 01 07 04 f6 05 f6"));
    ASSERT_EQ(outcome(nulls), "ok");
    EXPECT_TRUE(nulls->kid);     // null is an item
    EXPECT_FALSE(nulls->note);   // nullable: null means absent
    EXPECT_EQ(outcome(cbor::decode<MaybeKid>(hex("a3 01 07 04 01 04 02"))), "duplicate_field");
}

TEST(StructFields, MissingRequiredField) {
    const auto bytes = hex("a1 01 07");
    auto r = cbor::decode<Profile>(bytes);
    ASSERT_EQ(outcome(r), "missing_field");
    EXPECT_EQ(r.error().offset, 0u);   // the map
    EXPECT_EQ(path_of(r.error()), "k2");
}

TEST(StructFields, AnEntryErrorComesBeforeAMissingField) {
    auto r = cbor::decode<Profile>(hex("a2 01 07 03 61 78"));   // age is text, name is missing
    ASSERT_EQ(outcome(r), "type_mismatch");
    EXPECT_EQ(path_of(r.error()), "k3");
}

TEST(StructFields, NullForAPlainOptionalIsATypeMismatch) {
    auto r = cbor::decode<Profile>(hex("a3 01 07 02 61 61 03 f6"));
    ASSERT_EQ(outcome(r), "type_mismatch");
    EXPECT_EQ(r.error().offset, 7u);
    EXPECT_EQ(r.error().expected, cbor::ItemType::unsigned_int);
    EXPECT_EQ(r.error().actual, cbor::ItemType::null);
    EXPECT_EQ(path_of(r.error()), "k3");
}

TEST(StructFields, NullableAcceptsNull) {
    auto n = cbor::decode<Profile>(hex("a3 01 07 02 61 61 20 f6"));
    ASSERT_EQ(outcome(n), "ok");
    EXPECT_FALSE(n->note);
    auto v = cbor::decode<Profile>(hex("a3 01 07 02 61 61 20 61 78"));
    ASSERT_EQ(outcome(v), "ok");
    EXPECT_EQ(v->note, std::optional<std::string>("x"));
    // undefined is not null
    EXPECT_EQ(outcome(cbor::decode<Profile>(hex("a3 01 07 02 61 61 20 f7"))), "type_mismatch");
}

TEST(StructFields, DuplicateField) {
    const auto bytes = hex("a3 01 07 02 61 61 01 08");
    auto r = cbor::decode<Profile>(bytes);
    ASSERT_EQ(outcome(r), "duplicate_field");
    EXPECT_EQ(r.error().offset, 6u);   // the second key
    EXPECT_EQ(path_of(r.error()), "k1");
    // Detected before the repeated value is read.
    EXPECT_EQ(outcome(cbor::decode<Profile>(hex("a3 01 07 02 61 61 01 61 78"))), "duplicate_field");
}

TEST(StructFields, ValueErrorsCarryTheFieldKey) {
    auto r = cbor::decode<Profile>(hex("a2 01 61 78 02 61 61"));
    ASSERT_EQ(outcome(r), "type_mismatch");
    EXPECT_EQ(r.error().offset, 2u);
    EXPECT_EQ(path_of(r.error()), "k1");

    auto m = cbor::decode<Profile>(hex("80"));
    ASSERT_EQ(outcome(m), "type_mismatch");
    EXPECT_EQ(m.error().expected, cbor::ItemType::map);
    EXPECT_EQ(m.error().actual, cbor::ItemType::array);
}

TEST(StructFields, IndefiniteLengthIsReportedWhenRead) {
    auto r = cbor::decode<Profile>(hex("a2 01 07 02 7f 61 61 ff"));
    ASSERT_EQ(outcome(r), "unsupported_indefinite_length");
    EXPECT_EQ(path_of(r.error()), "k2");
    EXPECT_EQ(outcome(cbor::decode<Profile>(hex("bf 01 07 02 61 61 ff"))), "unsupported_indefinite_length");
}

TEST(StructFields, TextKeysCompareBytewise) {
    auto t = cbor::decode<TextKeyed>(hex("a2 62 69 64 61 6d 62 74 73 05"));
    ASSERT_EQ(outcome(t), "ok");
    EXPECT_EQ(t->id, "m");
    EXPECT_EQ(t->ts, std::optional<uint64_t>(5));

    auto upper = cbor::decode<TextKeyed>(hex("a1 62 49 44 61 6d"));   // "ID" is not "id"
    ASSERT_EQ(outcome(upper), "unknown_field");
    EXPECT_EQ(upper.error().offset, 1u);
    auto lenient = cbor::decode<LenientText>(hex("a1 62 49 44 61 6d"));
    ASSERT_EQ(outcome(lenient), "missing_field");
    EXPECT_EQ(path_of(lenient.error()), "t0");   // the field-table index, not a wire key

    auto dup = cbor::decode<TextKeyed>(hex("a2 62 69 64 61 6d 62 69 64 61 6e"));
    ASSERT_EQ(outcome(dup), "duplicate_field");
    EXPECT_EQ(dup.error().offset, 6u);
    EXPECT_EQ(path_of(dup.error()), "t0");

    auto value = cbor::decode<TextKeyed>(hex("a2 62 69 64 61 6d 62 74 73 20"));
    ASSERT_EQ(outcome(value), "type_mismatch");
    EXPECT_EQ(path_of(value.error()), "t1");
}

TEST(StructFields, AnIndefiniteTextKeyCannotBeCompared) {
    auto r = cbor::decode<TextKeyed>(hex("a1 7f 62 69 64 ff 61 6d"));
    ASSERT_EQ(outcome(r), "unsupported_indefinite_length");
    EXPECT_EQ(r.error().offset, 1u);
}

TEST(StructFields, CodecOverride) {
    EXPECT_EQ(encoded(Overridden{5, 12, std::nullopt}), "a3 01 05 02 62 31 32 03 f6");
    EXPECT_EQ(encoded(Overridden{5, 12, 7}), "a3 01 05 02 62 31 32 03 61 37");

    auto o = cbor::decode<Overridden>(hex("a3 01 05 02 62 31 32 03 61 37"));
    ASSERT_EQ(outcome(o), "ok");
    EXPECT_EQ(o->text, 12);
    EXPECT_EQ(o->maybe, std::optional<int>(7));

    auto n = cbor::decode<Overridden>(hex("a3 01 05 02 62 31 32 03 f6"));
    ASSERT_EQ(outcome(n), "ok");
    EXPECT_FALSE(n->maybe);

    auto bad = cbor::decode<Overridden>(hex("a2 01 05 02 61 78"));
    ASSERT_EQ(outcome(bad), "invalid_value");
    EXPECT_EQ(bad.error().offset, 4u);
    EXPECT_EQ(path_of(bad.error()), "k2");
    // The override replaces Codec<int>: an integer is now the wrong type.
    EXPECT_EQ(outcome(cbor::decode<Overridden>(hex("a2 01 05 02 0c"))), "type_mismatch");
}

TEST(StructFields, NestedErrorsBuildTheWholePath) {
    const auto bytes = hex("a1 02 81 a1 03 61 78");   // {2: [{3: "x"}]}
    auto r = cbor::decode<Message>(bytes);
    ASSERT_EQ(outcome(r), "type_mismatch");
    EXPECT_EQ(r.error().offset, 5u);
    EXPECT_EQ(path_of(r.error()), "k2 i0 k3");

    auto missing = cbor::decode<Message>(hex("a2 02 80 04 a0"));   // extra is {}: its 3 is missing
    ASSERT_EQ(outcome(missing), "missing_field");
    EXPECT_EQ(missing.error().offset, 4u);
    EXPECT_EQ(path_of(missing.error()), "k4 k3");
}

TEST(StructFields, RecursiveTypes) {
    const Tree tree{1, {Tree{2, {}}, Tree{3, {Tree{4, {}}}}}};
    auto bytes = cbor::encode(tree);
    ASSERT_EQ(outcome(bytes), "ok");
    auto back = cbor::decode<Tree>(*bytes);
    ASSERT_EQ(outcome(back), "ok");
    ASSERT_EQ(back->kids.size(), 2u);
    EXPECT_EQ(back->kids[1].kids[0].value, 4u);
}

TEST(StructFields, ADeepPathKeepsItsOutermostAndInnermostNodes) {
    // {2: [{2: [ ... {1: "x"} ... ]}]} nine levels down: nineteen nodes, the eight outermost and
    // the eight innermost survive.
    const auto bytes = hex("a1 02 81 a1 02 81 a1 02 81 a1 02 81 a1 02 81 a1 02 81 a1 02 81"
                           " a1 02 81 a1 02 81 a1 01 61 78");
    auto r = cbor::decode<Tree>(bytes);
    ASSERT_EQ(outcome(r), "type_mismatch");
    EXPECT_EQ(r.error().offset, 29u);
    EXPECT_TRUE(r.error().path.truncated());
    EXPECT_EQ(r.error().path.depth(), 19u);
    EXPECT_EQ(path_of(r.error()), "k2 i0 k2 i0 k2 i0 k2 i0 i0 k2 i0 k2 i0 k2 i0 k1");
}

// A text-keyed field's node holds its field-table index and the key as the table declares it.
TEST(StructFields, TextKeyNodesCarryTheirName) {
    // {"name": "tri", "points": [{3: "x"}]}
    auto r = cbor::decode<Shape>(hex("a2 64 6e 61 6d 65 63 74 72 69"
                                     " 66 70 6f 69 6e 74 73 81 a1 03 61 78"));
    ASSERT_EQ(outcome(r), "type_mismatch");
    EXPECT_EQ(r.error().offset, 20u);
    ASSERT_EQ(r.error().path.size(), 3u);
    EXPECT_EQ(r.error().path[0].kind, PathNode::Kind::text_key);
    EXPECT_EQ(r.error().path[0].value, 1);
    EXPECT_EQ(r.error().path[0].name, "points");
    EXPECT_EQ(path_of(r.error()), "t1 i0 k3");
    EXPECT_TRUE(r.error().path[2].name.empty());   // an integer key has no name

    auto missing = cbor::decode<Shape>(hex("a1 64 6e 61 6d 65 63 74 72 69"));   // {"name": "tri"}
    ASSERT_EQ(outcome(missing), "missing_field");
    ASSERT_EQ(missing.error().path.size(), 1u);
    EXPECT_EQ(missing.error().path[0].kind, PathNode::Kind::text_key);
    EXPECT_EQ(missing.error().path[0].value, 1);
    EXPECT_EQ(missing.error().path[0].name, "points");

    // {"name": "a", "name": "b"}
    auto dup = cbor::decode<Shape>(hex("a2 64 6e 61 6d 65 61 61 64 6e 61 6d 65 61 62"));
    ASSERT_EQ(outcome(dup), "duplicate_field");
    EXPECT_EQ(dup.error().offset, 8u);
    ASSERT_EQ(dup.error().path.size(), 1u);
    EXPECT_EQ(dup.error().path[0].kind, PathNode::Kind::text_key);
    EXPECT_EQ(dup.error().path[0].value, 0);
    EXPECT_EQ(dup.error().path[0].name, "name");
}

// A declared key's name is never a null view, even when the key is empty; a nameless node means
// a custom Codec added it.
TEST(StructFields, EmptyDeclaredKeyNameIsNotNull) {
    auto r = cbor::decode<NullKeyed>(hex("a1 60 61 78"));   // {"": "x"}
    ASSERT_EQ(outcome(r), "type_mismatch");
    ASSERT_EQ(r.error().path.size(), 1u);
    EXPECT_EQ(r.error().path[0].kind, PathNode::Kind::text_key);
    EXPECT_NE(r.error().path[0].name.data(), nullptr);
    EXPECT_TRUE(r.error().path[0].name.empty());
}
