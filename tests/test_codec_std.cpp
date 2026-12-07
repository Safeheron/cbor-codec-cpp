// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Built-in Codecs for standard containers (USAGE.md §5.1).
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <tuple>
#include <vector>
#include <cbor-codec/codec_std.h>
#include <cbor-codec/decode.h>
#include <cbor-codec/encode.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;
using cbor::PathNode;
using cbor::detail::has_codec_decode_v;
using cbor::detail::has_codec_encode_v;
using cbor::detail::has_codec_v;

namespace {

struct NoCodec {};

// Counts the nodes a map allocates, to show decoding builds the map with its own allocator.
int map_allocations = 0;

template <typename T>
struct CountingAllocator {
    using value_type = T;
    CountingAllocator() = default;
    template <typename U>
    CountingAllocator(const CountingAllocator<U>&) noexcept {}
    T* allocate(std::size_t n) {
        ++map_allocations;
        return std::allocator<T>{}.allocate(n);
    }
    void deallocate(T* p, std::size_t n) noexcept { std::allocator<T>{}.deallocate(p, n); }
    friend bool operator==(CountingAllocator, CountingAllocator) noexcept { return true; }
    friend bool operator!=(CountingAllocator, CountingAllocator) noexcept { return false; }
};

// Records the largest single allocation in bytes, and refuses one above kAllocationCap the way an
// accounted heap (an enclave's, or one under strict overcommit) does: with std::bad_alloc.
// Allocations are also counted per type, so that the bookkeeping MSVC's debug library allocates
// through the rebound allocator (a container proxy) is not counted with the elements.
constexpr std::size_t kAllocationCap = std::size_t{1} << 20;
std::size_t largest_allocation = 0;
template <typename T>
int allocations_of = 0;
template <typename T>
std::size_t first_allocation_of = 0;   // in bytes

template <typename T>
void reset_allocations() {
    largest_allocation = 0;
    allocations_of<T> = 0;
    first_allocation_of<T> = 0;
}

template <typename T>
struct CappedAllocator {
    using value_type = T;
    CappedAllocator() = default;
    template <typename U>
    CappedAllocator(const CappedAllocator<U>&) noexcept {}
    T* allocate(std::size_t n) {
        const std::size_t limit = (std::numeric_limits<std::size_t>::max)() / sizeof(T);
        const std::size_t bytes = n > limit ? (std::numeric_limits<std::size_t>::max)()
                                            : n * sizeof(T);
        largest_allocation = (std::max)(largest_allocation, bytes);
        if (allocations_of<T>++ == 0) first_allocation_of<T> = bytes;
        if (bytes > kAllocationCap) throw std::bad_alloc();
        return std::allocator<T>{}.allocate(n);
    }
    void deallocate(T* p, std::size_t n) noexcept { std::allocator<T>{}.deallocate(p, n); }
    friend bool operator==(CappedAllocator, CappedAllocator) noexcept { return true; }
    friend bool operator!=(CappedAllocator, CappedAllocator) noexcept { return false; }
};

// An array head declaring `count` items, then `count` copies of the one-byte item `item`.
std::vector<uint8_t> declared_array(std::uint16_t count, uint8_t item) {
    std::vector<uint8_t> bytes{0x99, static_cast<uint8_t>(count >> 8),
                               static_cast<uint8_t>(count & 0xff)};
    bytes.insert(bytes.end(), count, item);
    return bytes;
}

// Keys that differ only in letter case are equivalent.
struct CaseInsensitive {
    bool operator()(const std::string& a, const std::string& b) const {
        const auto lower = [](char c) { return std::tolower(static_cast<unsigned char>(c)); };
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                            [&](char x, char y) { return lower(x) < lower(y); });
    }
};

template <typename T>
std::string encoded(const T& value) {
    auto bytes = cbor::encode(value);
    return bytes ? to_hex(*bytes) : outcome(bytes);
}

template <typename T>
std::string decoded_outcome(const char* input) {
    const auto bytes = hex(input);
    return outcome(cbor::decode<T>(bytes));
}

// The error path as "k2 i0 t1 mv1 mk0" (integer_key / array_index / text_key / map_value /
// map_key, each with its value; a map node's value is the entry's position).
std::string path_of(const cbor::Error& e) {
    std::string out;
    for (std::size_t i = 0; i < e.path.size(); ++i) {
        if (i > 0) out += ' ';
        switch (e.path[i].kind) {
        case PathNode::Kind::integer_key: out += 'k'; break;
        case PathNode::Kind::array_index: out += 'i'; break;
        case PathNode::Kind::text_key: out += 't'; break;
        case PathNode::Kind::map_value: out += "mv"; break;
        case PathNode::Kind::map_key: out += "mk"; break;
        }
        out += std::to_string(e.path[i].value);
    }
    return out;
}

}  // namespace

// A composite exists only when its element types have a Codec.
static_assert(has_codec_v<std::vector<std::string>> && has_codec_v<std::array<int, 2>>);
static_assert(has_codec_v<std::tuple<int, bool>> && has_codec_v<std::map<int, std::string>>);
static_assert(has_codec_v<std::optional<int>>);
static_assert(!has_codec_v<std::vector<NoCodec>> && !has_codec_v<std::array<NoCodec, 1>>);
static_assert(!has_codec_v<std::tuple<int, NoCodec>> && !has_codec_v<std::map<int, NoCodec>>);
static_assert(!has_codec_v<std::map<NoCodec, int>> && !has_codec_v<std::optional<NoCodec>>);
// An encode-only element type gives an encode-only composite.
static_assert(has_codec_encode_v<std::vector<std::string_view>>);
static_assert(!has_codec_decode_v<std::vector<std::string_view>>);
static_assert(!has_codec_decode_v<std::array<std::string_view, 1>>);
static_assert(!has_codec_decode_v<std::tuple<int, std::string_view>>);
static_assert(!has_codec_decode_v<std::map<int, std::string_view>>);
static_assert(!has_codec_decode_v<std::optional<std::string_view>>);
static_assert(has_codec_decode_v<std::map<std::string, std::vector<int>>>);

TEST(CodecStd, VectorIsAnArray) {
    EXPECT_EQ(encoded(std::vector<int>{1, -1}), "82 01 20");
    EXPECT_EQ(encoded(std::vector<std::string>{"a", ""}), "82 61 61 60");
    EXPECT_EQ(encoded(std::vector<int>{}), "80");
    EXPECT_EQ(encoded(std::vector<bool>{true, false}), "82 f5 f4");
    // Byte vectors stay byte strings; a vector of byte vectors is an array of byte strings.
    EXPECT_EQ(encoded(std::vector<uint8_t>{1}), "41 01");
    EXPECT_EQ((encoded(std::vector<std::vector<uint8_t>>{{1}, {}})), "82 41 01 40");

    auto v = cbor::decode<std::vector<std::vector<uint8_t>>>(hex("82 41 01 40"));
    ASSERT_EQ(outcome(v), "ok");
    ASSERT_EQ(v->size(), 2u);
    EXPECT_EQ(to_hex((*v)[0]), "01");
    EXPECT_TRUE((*v)[1].empty());

    auto b = cbor::decode<std::vector<bool>>(hex("82 f5 f4"));
    ASSERT_EQ(outcome(b), "ok");
    EXPECT_EQ(*b, (std::vector<bool>{true, false}));
}

TEST(CodecStd, VectorElementErrorsCarryTheirIndex) {
    const auto bytes = hex("83 01 02 61 78");   // [1, 2, "x"]
    auto r = cbor::decode<std::vector<int>>(bytes);
    ASSERT_EQ(outcome(r), "type_mismatch");
    EXPECT_EQ(r.error().offset, 3u);
    EXPECT_EQ(path_of(r.error()), "i2");
    EXPECT_EQ(decoded_outcome<std::vector<int>>("a0"), "type_mismatch");
}

// A vector reserves its declared length before decoding the items, up to 64 KiB of element
// storage; a longer one grows from there as its items decode. The declared length is only a
// claim: each item takes at least one byte of input but sizeof(T) bytes of memory.
static_assert(cbor::detail::kMaxReserveBytes == std::size_t{64} * 1024);

TEST(CodecStd, VectorReservesTheDeclaredLength) {
    reset_allocations<uint64_t>();
    auto r = cbor::decode<std::vector<uint64_t, CappedAllocator<uint64_t>>>(
        declared_array(100, 0x01));
    ASSERT_EQ(outcome(r), "ok");
    EXPECT_EQ(r->size(), 100u);
    EXPECT_EQ(allocations_of<uint64_t>, 1);   // reserved once, never grown
    EXPECT_EQ(first_allocation_of<uint64_t>, 100 * sizeof(uint64_t));
}

TEST(CodecStd, VectorReservesAtMost64KiB) {
    // 10000 items of 8 bytes: 80000 bytes of element storage, more than the limit.
    reset_allocations<uint64_t>();
    auto r = cbor::decode<std::vector<uint64_t, CappedAllocator<uint64_t>>>(
        declared_array(10000, 0x01));
    ASSERT_EQ(outcome(r), "ok");
    ASSERT_EQ(r->size(), 10000u);
    EXPECT_EQ(r->back(), 1u);
    EXPECT_EQ(first_allocation_of<uint64_t>, std::size_t{64 * 1024});
}

TEST(CodecStd, VectorReservationDoesNotGrowWithTheDeclaredLength) {
    // Items that do not decode: the integer 0 is not a byte string. Reserving the whole declared
    // length would take 4096 x 2592 bytes (10 MiB) or 65535 x 2592 bytes (160 MiB) before the
    // first item fails; the allocator refuses both, which would turn the first item's
    // type_mismatch into out_of_memory.
    using Key = std::array<uint8_t, 2592>;   // the size of an ML-DSA-87 public key
    const std::uint16_t counts[2] = {4096, 65535};
    std::size_t largest[2] = {};
    for (int i = 0; i < 2; ++i) {
        reset_allocations<Key>();
        auto r = cbor::decode<std::vector<Key, CappedAllocator<Key>>>(
            declared_array(counts[i], 0x00));
        ASSERT_EQ(outcome(r), "type_mismatch");
        EXPECT_EQ(path_of(r.error()), "i0");
        largest[i] = largest_allocation;
    }
    EXPECT_LE(largest[0], std::size_t{64 * 1024});
    EXPECT_EQ(largest[0], largest[1]);
}

TEST(CodecStd, NestedElementsBuildTheWholePath) {
    const auto bytes = hex("82 80 82 00 18 ff");   // [[], [0, 255]]
    auto r = cbor::decode<std::vector<std::vector<uint8_t>>>(bytes);
    ASSERT_EQ(outcome(r), "type_mismatch");   // an array is not a byte string
    EXPECT_EQ(path_of(r.error()), "i0");
    auto n = cbor::decode<std::vector<std::vector<int8_t>>>(bytes);
    ASSERT_EQ(outcome(n), "integer_overflow");
    EXPECT_EQ(n.error().offset, 4u);
    EXPECT_EQ(path_of(n.error()), "i1 i1");
}

TEST(CodecStd, IndefiniteLengthContainersAreUnsupported) {
    EXPECT_EQ(decoded_outcome<std::vector<int>>("9f 01 ff"), "unsupported_indefinite_length");
    EXPECT_EQ((decoded_outcome<std::map<int, int>>("bf 01 02 ff")), "unsupported_indefinite_length");
}

TEST(CodecStd, StdArrayNeedsTheExactLength) {
    EXPECT_EQ((encoded(std::array<int, 2>{7, 8})), "82 07 08");
    auto a = cbor::decode<std::array<std::string, 2>>(hex("82 61 61 61 62"));
    ASSERT_EQ(outcome(a), "ok");
    EXPECT_EQ((*a)[1], "b");

    const auto short_input = hex("81 01");
    auto r = cbor::decode<std::array<int, 2>>(short_input);
    ASSERT_EQ(outcome(r), "length_mismatch");
    EXPECT_EQ(r.error().offset, 0u);
    EXPECT_EQ((decoded_outcome<std::array<int, 1>>("82 01 02")), "length_mismatch");

    auto e = cbor::decode<std::array<int, 2>>(hex("82 01 f6"));
    ASSERT_EQ(outcome(e), "type_mismatch");
    EXPECT_EQ(path_of(e.error()), "i1");
}

TEST(CodecStd, TupleIsAnArrayByPosition) {
    using T = std::tuple<int, std::string, bool>;
    EXPECT_EQ(encoded(T{-1, "a", true}), "83 20 61 61 f5");
    auto t = cbor::decode<T>(hex("83 20 61 61 f5"));
    ASSERT_EQ(outcome(t), "ok");
    EXPECT_EQ(*t, (T{-1, "a", true}));

    EXPECT_EQ(decoded_outcome<T>("82 20 61 61"), "length_mismatch");
    EXPECT_EQ(decoded_outcome<T>("84 20 61 61 f5 f5"), "length_mismatch");
    auto e = cbor::decode<T>(hex("83 20 61 61 01"));
    ASSERT_EQ(outcome(e), "type_mismatch");
    EXPECT_EQ(path_of(e.error()), "i2");
    EXPECT_EQ(encoded(std::tuple<>{}), "80");
}

TEST(CodecStd, MapIsWrittenInKeyOrder) {
    EXPECT_EQ((encoded(std::map<int, std::string>{{2, "b"}, {-1, "a"}})), "a2 20 61 61 02 61 62");
    EXPECT_EQ((encoded(std::map<std::string, int>{{"b", 2}, {"a", 1}})), "a2 61 61 01 61 62 02");
    EXPECT_EQ((encoded(std::map<int, int>{})), "a0");

    auto m = cbor::decode<std::map<uint8_t, std::vector<uint8_t>>>(hex("a2 02 41 bb 01 41 aa"));
    ASSERT_EQ(outcome(m), "ok");
    ASSERT_EQ(m->size(), 2u);
    EXPECT_EQ(to_hex(m->at(1)), "aa");
}

TEST(CodecStd, MapRejectsADuplicateKey) {
    const auto bytes = hex("a2 01 61 61 01 61 62");   // {1: "a", 1: "b"}
    auto r = cbor::decode<std::map<int, std::string>>(bytes);
    ASSERT_EQ(outcome(r), "duplicate_key");
    EXPECT_EQ(r.error().offset, 4u);   // the second key
    EXPECT_EQ(path_of(r.error()), "mk1");

    auto t = cbor::decode<std::map<std::string, int>>(hex("a2 61 61 01 61 61 02"));
    ASSERT_EQ(outcome(t), "duplicate_key");
    EXPECT_EQ(t.error().offset, 4u);
    EXPECT_EQ(path_of(t.error()), "mk1");
}

// An error in an entry's value gains a map_value node, one in its key a map_key node, whatever
// the key type. Each holds the entry's position in the map, never the key, which is input data.
TEST(CodecStd, MapErrorsSayKeyOrValueButNeverTheKey) {
    auto v = cbor::decode<std::map<int, int>>(hex("a2 01 01 05 61 78"));
    ASSERT_EQ(outcome(v), "type_mismatch");
    EXPECT_EQ(v.error().offset, 4u);
    EXPECT_EQ(path_of(v.error()), "mv1");
    EXPECT_EQ(v.error().path[0].value, 1);   // the second entry

    auto k = cbor::decode<std::map<int, int>>(hex("a1 61 78 01"));   // the key itself is wrong
    ASSERT_EQ(outcome(k), "type_mismatch");
    EXPECT_EQ(k.error().offset, 1u);
    EXPECT_EQ(path_of(k.error()), "mk0");
    EXPECT_EQ(k.error().path[0].value, 0);   // the first entry

    auto text = cbor::decode<std::map<std::string, std::vector<int>>>(hex("a1 61 61 82 01 61 78"));
    ASSERT_EQ(outcome(text), "type_mismatch");
    EXPECT_EQ(text.error().offset, 5u);
    EXPECT_EQ(path_of(text.error()), "mv0 i1");

    // A composite key reports where inside the key it went wrong.
    auto pair = cbor::decode<std::map<std::tuple<int, int>, int>>(hex("a1 82 01 61 78 05"));
    ASSERT_EQ(outcome(pair), "type_mismatch");
    EXPECT_EQ(pair.error().offset, 3u);
    EXPECT_EQ(path_of(pair.error()), "mk0 i1");
}

// The entry's position counts from 0, for an error in a key, in a value, and for duplicate_key.
TEST(CodecStd, MapNodesCarryTheEntryPosition) {
    using M = std::map<uint64_t, std::string>;
    auto value = cbor::decode<M>(hex("a2 01 61 61 02 03"));   // {1: "a", 2: 3}
    ASSERT_EQ(outcome(value), "type_mismatch");
    EXPECT_EQ(value.error().offset, 5u);
    ASSERT_EQ(value.error().path.size(), 1u);
    EXPECT_EQ(value.error().path[0].kind, PathNode::Kind::map_value);
    EXPECT_EQ(value.error().path[0].value, 1);

    auto key = cbor::decode<M>(hex("a2 61 78 61 61 02 61 62"));   // {"x": "a", 2: "b"}
    ASSERT_EQ(outcome(key), "type_mismatch");
    EXPECT_EQ(key.error().offset, 1u);
    ASSERT_EQ(key.error().path.size(), 1u);
    EXPECT_EQ(key.error().path[0].kind, PathNode::Kind::map_key);
    EXPECT_EQ(key.error().path[0].value, 0);

    auto dup = cbor::decode<M>(hex("a3 01 61 61 02 61 62 01 61 63"));   // {1: "a", 2: "b", 1: "c"}
    ASSERT_EQ(outcome(dup), "duplicate_key");
    EXPECT_EQ(dup.error().offset, 7u);
    ASSERT_EQ(dup.error().path.size(), 1u);
    EXPECT_EQ(dup.error().path[0].kind, PathNode::Kind::map_key);
    EXPECT_EQ(dup.error().path[0].value, 2);
}

TEST(CodecStd, MapWithItsOwnOrderAndAllocator) {
    using Descending = std::map<int, int, std::greater<int>>;
    EXPECT_EQ((encoded(Descending{{1, 10}, {2, 20}})), "a2 02 14 01 0a");   // the comparator's order
    auto d = cbor::decode<Descending>(hex("a2 01 0a 02 14"));
    ASSERT_EQ(outcome(d), "ok");
    EXPECT_EQ(d->begin()->first, 2);
    EXPECT_EQ((decoded_outcome<Descending>("a2 01 0a 01 14")), "duplicate_key");

    // Duplicates are judged by the comparator: "a" and "A" are the same key here.
    auto ci = cbor::decode<std::map<std::string, int, CaseInsensitive>>(hex("a2 61 61 01 61 41 02"));
    ASSERT_EQ(outcome(ci), "duplicate_key");
    EXPECT_EQ(ci.error().offset, 4u);

    using Counted = std::map<int, int, std::less<int>, CountingAllocator<std::pair<const int, int>>>;
    const int before = map_allocations;
    auto c = cbor::decode<Counted>(hex("a2 01 0a 02 14"));
    ASSERT_EQ(outcome(c), "ok");
    EXPECT_EQ(c->size(), 2u);
    // At least one node per entry came from the map's allocator (some standard libraries also
    // allocate a sentinel node there).
    EXPECT_GE(map_allocations, before + 2);
}

TEST(CodecStd, EncodingErrorsInsideContainers) {
    EXPECT_EQ((encoded(std::map<int, std::string>{{1, "ok"}, {2, "\xff"}})), "invalid_utf8");
    EXPECT_EQ((encoded(std::tuple<int, std::optional<int>>{1, std::nullopt})), "invalid_value");
    EXPECT_EQ((encoded(std::vector<std::map<int, std::optional<int>>>{{{1, std::nullopt}}})),
              "invalid_value");
}

TEST(CodecStd, OptionalOutsideAFieldIsItsValue) {
    EXPECT_EQ(encoded(std::optional<int>{5}), "05");
    EXPECT_EQ(encoded(std::optional<int>{}), "invalid_value");
    EXPECT_EQ(encoded(std::vector<std::optional<int>>{1, std::nullopt}), "invalid_value");

    auto o = cbor::decode<std::optional<int>>(hex("05"));
    ASSERT_EQ(outcome(o), "ok");
    EXPECT_EQ(*o, std::optional<int>{5});
    EXPECT_EQ(decoded_outcome<std::optional<int>>("f6"), "type_mismatch");   // null is not an int
}

TEST(CodecStd, RoundTripsThroughNesting) {
    using M = std::map<uint8_t, std::array<uint8_t, 4>>;
    using T = std::tuple<std::vector<std::string>, M, std::optional<int64_t>>;
    const T value{{"x", "yz"}, M{{0, {1, 2, 3, 4}}, {7, {5, 6, 7, 8}}}, -9};
    auto bytes = cbor::encode(value);
    ASSERT_EQ(outcome(bytes), "ok");
    auto back = cbor::decode<T>(*bytes);
    ASSERT_EQ(outcome(back), "ok");
    EXPECT_EQ(*back, value);
}
