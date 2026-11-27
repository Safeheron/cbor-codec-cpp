// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Output-container detection and the TinyCBOR writer callback (USAGE.md §4.5).
#include <gtest/gtest.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>
#include <cbor-codec/detail/output.h>

namespace cbor = safeheron::cbor;
namespace detail = safeheron::cbor::detail;

namespace {

struct AppendOnly {
    std::vector<uint8_t> bytes;
    void append(const uint8_t* p, std::size_t n) { bytes.insert(bytes.end(), p, p + n); }
};

// Offers both interfaces; append must be the one used.
struct Both {
    using value_type = uint8_t;
    std::vector<uint8_t> bytes;
    int appends = 0;
    int inserts = 0;
    void append(const uint8_t* p, std::size_t n) {
        ++appends;
        bytes.insert(bytes.end(), p, p + n);
    }
    std::vector<uint8_t>::iterator end() { return bytes.end(); }
    void insert(std::vector<uint8_t>::iterator, const uint8_t* first, const uint8_t* last) {
        ++inserts;
        bytes.insert(bytes.end(), first, last);
    }
};

struct CharAppend {   // like std::string: an append, but of chars
    void append(const char*, std::size_t) {}
};
struct WideStorage {   // appends bytes, but data() is not over bytes
    std::vector<uint16_t> units;
    void append(const uint8_t*, std::size_t) {}
    const uint16_t* data() const { return units.data(); }
    std::size_t size() const { return units.size(); }
};
struct Opaque;   // never defined
struct OpaqueStorage {   // data() points at an incomplete type
    void append(const uint8_t*, std::size_t) {}
    const Opaque* data() const { return nullptr; }
    std::size_t size() const { return 0; }
};
struct ClassStorage {    // data() returns a class, not a pointer
    struct Bytes {
        const uint8_t* p;
    };
    void append(const uint8_t*, std::size_t) {}
    Bytes data() const { return {nullptr}; }
    std::size_t size() const { return 0; }
};
struct MutableStorage {  // data() only through non-const access
    std::vector<uint8_t> bytes;
    void append(const uint8_t*, std::size_t) {}
    uint8_t* data() { return bytes.data(); }
    std::size_t size() const { return bytes.size(); }
};
struct CharStorage {
    std::vector<char> chars;
    void append(const uint8_t*, std::size_t) {}
    const char* data() const { return chars.data(); }
    std::size_t size() const { return chars.size(); }
};
struct ThrowingStorage {
    void append(const uint8_t*, std::size_t) {}
    const uint8_t* data() const { throw std::runtime_error("no storage"); }
    std::size_t size() const { return 1; }
};
struct ThrowsBadAlloc {
    void append(const uint8_t*, std::size_t) { throw std::bad_alloc(); }
};
struct ThrowsOther {
    void append(const uint8_t*, std::size_t) { throw std::runtime_error("disk full"); }
};
// Throws on its first append (std::bad_alloc or another exception), stores afterwards.
struct FailsOnce {
    bool bad_alloc = true;
    int calls = 0;
    std::vector<uint8_t> bytes;
    void append(const uint8_t* p, std::size_t n) {
        if (++calls == 1) {
            if (bad_alloc) throw std::bad_alloc();
            throw std::runtime_error("disk full");
        }
        bytes.insert(bytes.end(), p, p + n);
    }
};

template <typename C>
SfhCborError write(detail::Sink& sink, C& out, const std::vector<uint8_t>& chunk) {
    sink.out = &out;
    return detail::write_chunk<C>(&sink, chunk.data(), chunk.size(), SfhCborEncoderAppendCborData);
}

}  // namespace

static_assert(detail::has_byte_insert_v<std::vector<uint8_t>>);
static_assert(!detail::has_byte_append_v<std::vector<uint8_t>>);
static_assert(detail::is_output_container_v<std::vector<std::byte>>);
static_assert(detail::has_byte_append_v<AppendOnly>);
static_assert(detail::has_byte_append_v<Both> && detail::has_byte_insert_v<Both>);
static_assert(!detail::is_output_container_v<std::string>);
static_assert(!detail::is_output_container_v<std::vector<char>>);
static_assert(!detail::is_output_container_v<std::vector<int8_t>>);   // signed char is not a byte type
static_assert(!detail::is_output_container_v<CharAppend>);
static_assert(!detail::is_output_container_v<const std::vector<uint8_t>>);
static_assert(!detail::is_output_container_v<int>);

// The fixed-buffer overloads take a writable span of any length, cv-qualified or not, and nothing
// else: not a read-only view, not an array, not a container.
static_assert(detail::is_writable_span_v<cbor::MutableByteView>);
static_assert(detail::is_writable_span_v<const cbor::MutableByteView>);
static_assert(detail::is_writable_span_v<safeheron::sbuf::span<uint8_t, 4>>);
static_assert(!detail::is_writable_span_v<cbor::ByteView>);
static_assert(!detail::is_writable_span_v<safeheron::sbuf::span<const uint8_t, 4>>);
static_assert(!detail::is_writable_span_v<std::array<uint8_t, 4>>);
static_assert(!detail::is_writable_span_v<std::vector<uint8_t>>);

// Only content that can be located (data() and size() over one-byte elements) can be checked for
// input overlapping the output.
static_assert(detail::has_byte_storage_v<std::vector<uint8_t>>);
static_assert(detail::has_byte_storage_v<std::vector<std::byte>>);
static_assert(!detail::has_byte_storage_v<AppendOnly>);
static_assert(!detail::has_byte_storage_v<WideStorage>);
static_assert(detail::has_byte_storage_v<CharStorage>);
// Never ill-formed: anything other than a pointer to bytes is simply not checked.
static_assert(!detail::has_byte_storage_v<OpaqueStorage>);
static_assert(!detail::has_byte_storage_v<ClassStorage>);
// Only const access is used: a non-const data() may have side effects (copy-on-write).
static_assert(!detail::has_byte_storage_v<MutableStorage>);

// The check is a backstop: a data() or size() that throws counts as no overlap.
TEST(Output, AThrowingDataCountsAsNoOverlap) {
    ThrowingStorage out;
    const uint8_t byte = 0;
    EXPECT_FALSE(detail::content_overlaps<ThrowingStorage>(&out, &byte, 1));
}

TEST(Output, RangesOverlap) {
    uint8_t mem[8] = {};
    EXPECT_TRUE(detail::ranges_overlap(mem, 4, mem + 3, 2));    // share mem[3]
    EXPECT_TRUE(detail::ranges_overlap(mem, 8, mem + 2, 2));    // inside
    EXPECT_TRUE(detail::ranges_overlap(mem + 2, 2, mem, 8));    // around
    EXPECT_FALSE(detail::ranges_overlap(mem, 4, mem + 4, 4));   // adjacent, after
    EXPECT_FALSE(detail::ranges_overlap(mem + 4, 4, mem, 4));   // adjacent, before
    EXPECT_FALSE(detail::ranges_overlap(mem, 8, mem + 2, 0));   // empty input
    EXPECT_FALSE(detail::ranges_overlap(mem, 0, mem, 8));       // empty output
}

TEST(Output, InsertPathAppendsAfterExistingContent) {
    std::vector<uint8_t> out = {0xee};
    detail::Sink sink;
    EXPECT_EQ(write(sink, out, {1, 2}), SfhCborNoError);
    EXPECT_EQ(write(sink, out, {3}), SfhCborNoError);
    EXPECT_EQ(out, (std::vector<uint8_t>{0xee, 1, 2, 3}));
    EXPECT_EQ(sink.written, 3u);
    EXPECT_FALSE(sink.failed);
}

TEST(Output, ByteValueType) {
    std::vector<std::byte> out;
    detail::Sink sink;
    EXPECT_EQ(write(sink, out, {0x41, 0x42}), SfhCborNoError);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[1], std::byte{0x42});
}

TEST(Output, AppendPathAndAppendWins) {
    AppendOnly a;
    detail::Sink s1;
    EXPECT_EQ(write(s1, a, {7}), SfhCborNoError);
    EXPECT_EQ(a.bytes, (std::vector<uint8_t>{7}));

    Both b;
    detail::Sink s2;
    EXPECT_EQ(write(s2, b, {8, 9}), SfhCborNoError);
    EXPECT_EQ(b.appends, 1);
    EXPECT_EQ(b.inserts, 0);
    EXPECT_EQ(b.bytes, (std::vector<uint8_t>{8, 9}));
}

TEST(Output, EmptyChunkWithNullData) {
    std::vector<uint8_t> out;
    detail::Sink sink;
    sink.out = &out;
    EXPECT_EQ(detail::write_chunk<std::vector<uint8_t>>(&sink, nullptr, 0, SfhCborEncoderAppendStringData),
              SfhCborNoError);
    EXPECT_TRUE(out.empty());
}

TEST(Output, ContainerExceptionsBecomeErrors) {
    ThrowsBadAlloc a;
    detail::Sink s1;
    EXPECT_EQ(write(s1, a, {1}), SfhCborErrorOutOfMemory);
    EXPECT_TRUE(s1.failed);
    EXPECT_EQ(s1.error, cbor::ErrorCode::out_of_memory);
    EXPECT_EQ(s1.written, 0u);

    ThrowsOther b;
    detail::Sink s2;
    EXPECT_EQ(write(s2, b, {1}), SfhCborErrorIO);
    EXPECT_TRUE(s2.failed);
    EXPECT_EQ(s2.error, cbor::ErrorCode::output_error);
}

// After a failure the writer no longer calls the container: TinyCBOR still hands over a string's
// payload after an out-of-memory on its length head. Every later chunk gets the recorded error.
TEST(Output, NoContainerCallAfterAFailure) {
    FailsOnce a;
    detail::Sink s1;
    EXPECT_EQ(write(s1, a, {1}), SfhCborErrorOutOfMemory);
    EXPECT_EQ(write(s1, a, {2, 3}), SfhCborErrorOutOfMemory);
    EXPECT_EQ(a.calls, 1);
    EXPECT_TRUE(a.bytes.empty());
    EXPECT_EQ(s1.error, cbor::ErrorCode::out_of_memory);
    EXPECT_EQ(s1.written, 0u);

    FailsOnce b;
    b.bad_alloc = false;
    detail::Sink s2;
    EXPECT_EQ(write(s2, b, {1}), SfhCborErrorIO);
    EXPECT_EQ(write(s2, b, {2}), SfhCborErrorIO);
    EXPECT_EQ(b.calls, 1);
    EXPECT_EQ(s2.error, cbor::ErrorCode::output_error);
}
