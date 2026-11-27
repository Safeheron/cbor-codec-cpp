// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Container encoders, nesting, counts, handle identity, and the Codec contract (USAGE.md §4.4,
// §5.3). Uses only Codecs defined here, so it does not depend on the built-in mappings.
#include <gtest/gtest.h>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <cbor-codec/encoder.h>
#include <cbor-codec/parse.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;

namespace {

struct Num { uint64_t v; };
struct Txt { std::string_view s; };
struct Flag { bool b; };
struct WritesNothing {};
struct WritesTwo {};
struct LeavesOpen {};
struct Rejects {};
struct Throws {};
struct Stamp { int64_t seconds; };   // tag 1 + integer: one item
struct Pair { uint64_t a; uint64_t b; };   // a nested array built inside the Codec
struct CallsFinish {};

}  // namespace

template <> struct cbor::Codec<Num> {
    static Result<void> encode(Encoder& e, const Num& n) { return e.encode_uint(n.v); }
};
template <> struct cbor::Codec<Txt> {
    static Result<void> encode(Encoder& e, const Txt& t) { return e.encode_text(t.s); }
};
template <> struct cbor::Codec<Flag> {
    static Result<void> encode(Encoder& e, const Flag& f) { return e.encode_bool(f.b); }
};
template <> struct cbor::Codec<WritesNothing> {
    static Result<void> encode(Encoder&, const WritesNothing&) { return {}; }
};
template <> struct cbor::Codec<WritesTwo> {
    static Result<void> encode(Encoder& e, const WritesTwo&) {
        if (auto r = e.encode_uint(1); !r) return r;
        return e.encode_uint(2);
    }
};
template <> struct cbor::Codec<LeavesOpen> {
    static Result<void> encode(Encoder& e, const LeavesOpen&) {
        auto a = e.start_array(1);
        if (!a) return unexpected(a.error());
        return {};   // never closes it
    }
};
template <> struct cbor::Codec<Rejects> {
    static Result<void> encode(Encoder&, const Rejects&) { return fail(ErrorCode::invalid_value, 0); }
};
template <> struct cbor::Codec<Throws> {
    static Result<void> encode(Encoder&, const Throws&) { throw std::runtime_error("codec bug"); }
};
template <> struct cbor::Codec<Stamp> {
    static Result<void> encode(Encoder& e, const Stamp& s) {
        if (auto r = e.encode_tag(1); !r) return r;
        return e.encode_int(s.seconds);
    }
};
template <> struct cbor::Codec<Pair> {
    static Result<void> encode(Encoder& e, const Pair& p) {
        auto a = e.start_array(2);
        if (!a) return unexpected(a.error());
        if (auto r = a->add(Num{p.a}); !r) return r;
        if (auto r = a->add(Num{p.b}); !r) return r;
        return a->end();
    }
};
template <> struct cbor::Codec<CallsFinish> {
    static Result<void> encode(Encoder& e, const CallsFinish&) {
        if (auto r = e.encode_uint(0); !r) return r;
        auto f = e.finish();
        if (!f) return unexpected(f.error());
        return {};
    }
};

TEST(Containers, ArrayAndMap) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto map = enc.start_map(2);
    ASSERT_TRUE(map.has_value());
    ASSERT_TRUE(map->entry(Num{1}, Txt{"a"}).has_value());
    auto list = map->start_array(Num{2}, 3);
    ASSERT_TRUE(list.has_value());
    ASSERT_TRUE(list->add(Num{1}).has_value());
    ASSERT_TRUE(list->add(Num{2}).has_value());
    ASSERT_TRUE(list->add(Num{3}).has_value());
    ASSERT_TRUE(list->end().has_value());
    ASSERT_TRUE(map->end().has_value());
    auto n = enc.finish();
    ASSERT_TRUE(n.has_value());
    EXPECT_EQ(*n, out.size());
    EXPECT_EQ(to_hex(out), "a2 01 61 61 02 83 01 02 03");
    EXPECT_TRUE(cbor::parse(out).has_value());
}

TEST(Containers, EmptyContainers) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto outer = enc.start_array(2);
    ASSERT_TRUE(outer.has_value());
    auto a = outer->start_array(0);
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(a->end().has_value());
    auto m = outer->start_map(0);
    ASSERT_TRUE(m.has_value());
    ASSERT_TRUE(m->end().has_value());
    ASSERT_TRUE(outer->end().has_value());
    ASSERT_TRUE(enc.finish().has_value());
    EXPECT_EQ(to_hex(out), "82 80 a0");
}

// USAGE.md §4.4 "Nested Containers", with this file's Codecs in place of the built-in mappings.
TEST(Containers, UsageNestedExample) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto root = enc.start_map(3);
    ASSERT_TRUE(root.has_value());
    ASSERT_TRUE(root->entry(Num{1}, Txt{"alice"}).has_value());
    auto values = root->start_array(Num{2}, 2);
    ASSERT_TRUE(values.has_value());
    ASSERT_TRUE(values->add(Num{100}).has_value());
    ASSERT_TRUE(values->add(Num{200}).has_value());
    ASSERT_TRUE(values->end().has_value());
    auto options = root->start_map(Num{3}, 1);
    ASSERT_TRUE(options.has_value());
    ASSERT_TRUE(options->entry(Txt{"enabled"}, Flag{true}).has_value());
    ASSERT_TRUE(options->end().has_value());
    ASSERT_TRUE(root->end().has_value());
    ASSERT_TRUE(enc.finish().has_value());
    EXPECT_EQ(to_hex(out), "a3 01 65 61 6c 69 63 65 02 82 18 64 18 c8 03 a1 67 65 6e 61 62 6c 65 64 f5");
}

TEST(Containers, TooManyIsRefusedAtTheWrite) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto a = enc.start_array(1);
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(a->add(Num{1}).has_value());
    auto r = a->add(Num{2});
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(outcome(r), "too_many_items");
    EXPECT_EQ(to_hex(out), "81 01");   // the extra element was not written

    std::vector<uint8_t> out2;
    cbor::Encoder enc2(out2);
    auto m = enc2.start_map(1);
    ASSERT_TRUE(m->entry(Num{1}, Num{2}).has_value());
    EXPECT_EQ(outcome(m->entry(Num{3}, Num{4})), "too_many_items");
    EXPECT_EQ(to_hex(out2), "a1 01 02");
}

TEST(Containers, TooFewIsReportedByEnd) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto a = enc.start_array(2);
    ASSERT_TRUE(a->add(Num{1}).has_value());
    EXPECT_EQ(outcome(a->end()), "too_few_items");

    std::vector<uint8_t> out2;
    cbor::Encoder enc2(out2);
    auto m = enc2.start_map(2);
    ASSERT_TRUE(m->entry(Num{1}, Num{2}).has_value());
    EXPECT_EQ(outcome(m->end()), "too_few_items");
}

TEST(Containers, NestedContainerCountsAsOneElementWhenCreated) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto outer = enc.start_array(1);
    auto inner = outer->start_array(0);
    ASSERT_TRUE(inner.has_value());
    ASSERT_TRUE(inner->end().has_value());
    EXPECT_EQ(outcome(outer->add(Num{1})), "too_many_items");
}

TEST(Containers, ParentIsLockedWhileAChildIsOpen) {
    const auto with_open_child = [](auto&& action) {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto outer = enc.start_array(2);
        auto inner = outer->start_array(1);
        EXPECT_TRUE(inner.has_value());
        return outcome(action(enc, *outer));
    };
    EXPECT_EQ(with_open_child([](cbor::Encoder&, cbor::ArrayEncoder& o) { return o.add(Num{1}); }),
              "encoder_misuse");
    EXPECT_EQ(with_open_child([](cbor::Encoder&, cbor::ArrayEncoder& o) { return o.end(); }),
              "encoder_misuse");
    EXPECT_EQ(with_open_child([](cbor::Encoder& e, cbor::ArrayEncoder&) { return e.encode_uint(1); }),
              "encoder_misuse");
    EXPECT_EQ(with_open_child([](cbor::Encoder& e, cbor::ArrayEncoder&) { return e.finish(); }),
              "encoder_misuse");
    EXPECT_EQ(with_open_child([](cbor::Encoder& e, cbor::ArrayEncoder&) { return e.start_array(0); }),
              "encoder_misuse");
}

TEST(Containers, MisuseIsStickyLikeAnyOtherError) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto outer = enc.start_array(2);
    auto inner = outer->start_array(1);
    EXPECT_EQ(outcome(outer->add(Num{1})), "encoder_misuse");
    EXPECT_EQ(outcome(inner->add(Num{1})), "encoder_misuse");   // the first error
}

TEST(Containers, ClosedOrReplacedHandlesAreRefused) {
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto outer = enc.start_array(2);
        auto a = outer->start_array(0);
        ASSERT_TRUE(a->end().has_value());
        EXPECT_EQ(outcome(a->add(Num{1})), "encoder_misuse");   // already closed
    }
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto outer = enc.start_array(2);
        auto a = outer->start_array(0);
        ASSERT_TRUE(a->end().has_value());
        EXPECT_EQ(outcome(a->end()), "encoder_misuse");   // repeated end()
    }
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto outer = enc.start_array(2);
        auto a = outer->start_array(0);
        ASSERT_TRUE(a->end().has_value());
        auto b = outer->start_array(1);   // a new container at the level `a` used to hold
        ASSERT_TRUE(b.has_value());
        EXPECT_EQ(outcome(a->add(Num{1})), "encoder_misuse");
    }
}

// A moved-from handle is detached: it reports misuse but cannot reach, and so cannot fail, the
// Encoder; the moved-to handle carries on.
TEST(Containers, MovedFromHandleIsDetached) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto a = enc.start_array(2);
    ASSERT_TRUE(a.has_value());
    cbor::ArrayEncoder moved = std::move(*a);
    EXPECT_EQ(outcome(a->add(Num{1})), "encoder_misuse");
    EXPECT_EQ(outcome(a->end()), "encoder_misuse");
    ASSERT_TRUE(moved.add(Num{1}).has_value());
    ASSERT_TRUE(moved.add(Num{2}).has_value());
    ASSERT_TRUE(moved.end().has_value());
    ASSERT_TRUE(enc.finish().has_value());
    EXPECT_EQ(to_hex(out), "82 01 02");
}

TEST(Containers, CountsThatCannotBeDefiniteAreMisuse) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    EXPECT_EQ(outcome(enc.start_array(std::numeric_limits<std::size_t>::max())), "encoder_misuse");
    EXPECT_TRUE(out.empty());

    std::vector<uint8_t> out2;
    cbor::Encoder enc2(out2);
    const std::size_t too_many_pairs = (std::numeric_limits<std::size_t>::max() - 1) / 2 + 1;
    EXPECT_EQ(outcome(enc2.start_map(too_many_pairs)), "encoder_misuse");
    EXPECT_TRUE(out2.empty());
}

TEST(Containers, FixedBufferOverflowInsideAContainer) {
    uint8_t buf[3];
    cbor::Encoder enc{cbor::MutableByteView(buf)};
    auto a = enc.start_array(3);
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(a->add(Num{1}).has_value());
    ASSERT_TRUE(a->add(Num{2}).has_value());
    EXPECT_EQ(outcome(a->add(Num{3})), "buffer_too_small");
}

TEST(CodecContract, ExactlyOneItem) {
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto a = enc.start_array(2);
        EXPECT_EQ(outcome(a->add(WritesNothing{})), "encoder_misuse");
    }
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto a = enc.start_array(2);
        EXPECT_EQ(outcome(a->add(WritesTwo{})), "encoder_misuse");
    }
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto a = enc.start_array(2);
        EXPECT_EQ(outcome(a->add(LeavesOpen{})), "encoder_misuse");
    }
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        EXPECT_EQ(outcome(enc.encode(WritesNothing{})), "encoder_misuse");
    }
}

TEST(CodecContract, TagChainPlusValueIsOneItem) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto a = enc.start_array(1);
    ASSERT_TRUE(a->add(Stamp{1431027667}).has_value());
    ASSERT_TRUE(a->end().has_value());
    ASSERT_TRUE(enc.finish().has_value());
    EXPECT_EQ(to_hex(out), "81 c1 1a 55 4b bf d3");
}

// The Encoder& a Codec receives writes where the Codec's item goes, at any depth.
TEST(CodecContract, EncoderRefWritesAtTheCodecsPosition) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto m = enc.start_map(1);
    ASSERT_TRUE(m->entry(Num{7}, Pair{1, 2}).has_value());
    ASSERT_TRUE(m->end().has_value());
    ASSERT_TRUE(enc.finish().has_value());
    EXPECT_EQ(to_hex(out), "a1 07 82 01 02");

    std::vector<uint8_t> top;
    cbor::Encoder at_root(top);
    ASSERT_TRUE(at_root.encode(Pair{3, 4}).has_value());
    ASSERT_TRUE(at_root.finish().has_value());
    EXPECT_EQ(to_hex(top), "82 03 04");
}

TEST(CodecContract, FinishInsideACodecIsMisuse) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    EXPECT_EQ(outcome(enc.encode(CallsFinish{})), "encoder_misuse");
}

TEST(CodecContract, ACodecErrorIsKept) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto a = enc.start_array(2);
    auto r = a->add(Rejects{});
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(outcome(r), "invalid_value");
    EXPECT_EQ(outcome(a->add(Num{1})), "invalid_value");
    EXPECT_EQ(outcome(enc.finish()), "invalid_value");
}

TEST(CodecContract, AThrowingCodecFailsTheEncoder) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto a = enc.start_array(2);
    EXPECT_THROW((void)a->add(Throws{}), std::runtime_error);
    EXPECT_EQ(outcome(a->add(Num{1})), "encoder_misuse");
    EXPECT_EQ(outcome(enc.finish()), "encoder_misuse");
}

TEST(CodecContract, EntryIsNotATransaction) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto m = enc.start_map(1);
    EXPECT_EQ(outcome(m->entry(Num{5}, Rejects{})), "invalid_value");
    EXPECT_EQ(to_hex(out), "a1 05");   // the key stays written
}

namespace {
struct TagAfterValue {};    // writes a value, then a tag that would attach to the next item
struct SwallowsError {};    // ignores a refused write and reports success
struct SwapsContainer {};   // reaches outer handles: closes its container, opens a sibling
cbor::ArrayEncoder* g_filling = nullptr;   // the container SwapsContainer is filling
cbor::ArrayEncoder* g_parent = nullptr;    // its parent
}  // namespace

template <> struct cbor::Codec<TagAfterValue> {
    static Result<void> encode(Encoder& e, const TagAfterValue&) {
        if (auto r = e.encode_uint(5); !r) return r;
        return e.encode_tag(1);
    }
};
template <> struct cbor::Codec<SwallowsError> {
    static Result<void> encode(Encoder& e, const SwallowsError&) {
        (void)e.encode_text("alice");
        return {};
    }
};
template <> struct cbor::Codec<SwapsContainer> {
    static Result<void> encode(Encoder&, const SwapsContainer&) {
        if (auto r = g_filling->add(Num{1}); !r) return r;
        if (auto r = g_filling->end(); !r) return r;
        auto sibling = g_parent->start_array(1);
        if (!sibling) return unexpected(sibling.error());
        return sibling->add(Num{2});
    }
};

TEST(CodecContract, ATrailingTagIsMisuse) {
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto a = enc.start_array(2);
        EXPECT_EQ(outcome(a->add(TagAfterValue{})), "encoder_misuse");
        EXPECT_EQ(outcome(a->add(Num{7})), "encoder_misuse");
    }
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto m = enc.start_map(1);
        EXPECT_EQ(outcome(m->entry(TagAfterValue{}, Num{9})), "encoder_misuse");
    }
}

TEST(CodecContract, ASwallowedErrorStillFailsTheCall) {
    uint8_t buf[2];
    cbor::Encoder enc{cbor::MutableByteView(buf)};
    auto a = enc.start_array(1);
    ASSERT_EQ(outcome(a), "ok");
    EXPECT_EQ(outcome(a->add(SwallowsError{})), "buffer_too_small");
}

TEST(CodecContract, ItemMustLandInTheSameContainer) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto parent = enc.start_array(2);
    ASSERT_EQ(outcome(parent), "ok");
    auto filling = parent->start_array(1);
    ASSERT_EQ(outcome(filling), "ok");
    g_parent = &*parent;
    g_filling = &*filling;
    EXPECT_EQ(outcome(filling->add(SwapsContainer{})), "encoder_misuse");
    g_parent = nullptr;
    g_filling = nullptr;
}

TEST(Containers, NestedCountThatCannotBeDefiniteWritesNoKey) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto m = enc.start_map(1);
    ASSERT_EQ(outcome(m), "ok");
    EXPECT_EQ(outcome(m->start_array(Num{3}, std::numeric_limits<std::size_t>::max())), "encoder_misuse");
    EXPECT_EQ(to_hex(out), "a1");

    std::vector<uint8_t> out2;
    cbor::Encoder enc2(out2);
    auto m2 = enc2.start_map(1);
    const std::size_t too_many_pairs = (std::numeric_limits<std::size_t>::max() - 1) / 2 + 1;
    EXPECT_EQ(outcome(m2->start_map(Num{3}, too_many_pairs)), "encoder_misuse");
    EXPECT_EQ(to_hex(out2), "a1");
}

TEST(Containers, MoveAssignedHandleTakesOver) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto outer = enc.start_array(2);
    auto first = outer->start_array(0);
    ASSERT_EQ(outcome(first->end()), "ok");
    auto second = outer->start_array(1);
    *first = std::move(*second);
    EXPECT_EQ(outcome(second->add(Num{9})), "encoder_misuse");   // detached
    ASSERT_EQ(outcome(first->add(Num{1})), "ok");
    ASSERT_EQ(outcome(first->end()), "ok");
    ASSERT_EQ(outcome(outer->end()), "ok");
    ASSERT_EQ(outcome(enc.finish()), "ok");
    EXPECT_EQ(to_hex(out), "82 80 81 01");
}

TEST(Containers, ClosedMapHandleIsRefused) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto outer = enc.start_array(2);
    auto m = outer->start_map(0);
    ASSERT_EQ(outcome(m->end()), "ok");
    EXPECT_EQ(outcome(m->entry(Num{1}, Num{2})), "encoder_misuse");
}

TEST(Containers, DeepNestingKeepsHandlesValid) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    std::vector<cbor::ArrayEncoder> handles;
    auto first = enc.start_array(1);
    ASSERT_EQ(outcome(first), "ok");
    handles.push_back(std::move(*first));
    for (int i = 0; i < 100; ++i) {   // grows the Encoder's frame vector through reallocations
        auto next = handles.back().start_array(1);
        ASSERT_EQ(outcome(next), "ok");
        handles.push_back(std::move(*next));
    }
    ASSERT_EQ(outcome(handles.back().add(Num{7})), "ok");
    for (auto it = handles.rbegin(); it != handles.rend(); ++it) ASSERT_EQ(outcome(it->end()), "ok");
    ASSERT_EQ(outcome(enc.finish()), "ok");
    EXPECT_EQ(out.size(), 102u);   // 101 array headers and one integer
    // The encoder does not limit depth; reading back does (CBOR_CODEC_MAX_NESTING).
    const auto back = cbor::parse(out);
    if (101 < CBOR_CODEC_MAX_NESTING) {
        EXPECT_TRUE(back.has_value());
    } else {
        EXPECT_EQ(outcome(back), "nesting_too_deep");
    }
}
