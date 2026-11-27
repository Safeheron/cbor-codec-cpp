// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Top-level encode() / encode_to() (USAGE.md §4.1-§4.3, §4.5).
#include <gtest/gtest.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>
#include <cbor-codec/encode.h>
#include <cbor-codec/parse.h>
#include <cbor-codec/struct_mapping.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;

namespace {

// USAGE.md §4.5: a custom buffer with only append(const uint8_t*, size_t).
struct MyBytes {
    std::unique_ptr<uint8_t[]> buf;
    std::size_t size = 0, capacity = 0;
    void append(const uint8_t* data, std::size_t n) {
        if (size + n > capacity) {
            const std::size_t grown = (size + n) * 2;
            std::unique_ptr<uint8_t[]> bigger(new uint8_t[grown]);
            for (std::size_t i = 0; i < size; ++i) bigger[i] = buf[i];
            buf = std::move(bigger);
            capacity = grown;
        }
        for (std::size_t i = 0; i < n; ++i) buf[size + i] = data[i];
        size += n;
    }
    std::vector<uint8_t> bytes() const { return std::vector<uint8_t>(buf.get(), buf.get() + size); }
};

// Output containers whose data() is not a pointer to bytes. Only append or insert is required
// (USAGE.md §4.5), so whatever else a container has must not matter: a container is never tried
// as a fixed buffer, so its data() is never even looked at.
struct VoidDataBytes {   // MyBytes plus the untyped data() that send() and write() take
    MyBytes bytes;
    void append(const uint8_t* p, std::size_t n) { bytes.append(p, n); }
    const void* data() const { return bytes.buf.get(); }
    std::size_t size() const { return bytes.size; }
};
struct RefDataBytes {
    std::vector<uint8_t> storage;
    void append(const uint8_t* p, std::size_t n) { storage.insert(storage.end(), p, p + n); }
    const std::vector<uint8_t>& data() const { return storage; }
    std::size_t size() const { return storage.size(); }
};

struct ThrowsBadAlloc {
    void append(const uint8_t*, std::size_t) { throw std::bad_alloc(); }
};

struct OomCodec {};
struct BuggyCodec {};

}  // namespace

template <> struct cbor::Codec<OomCodec> {
    static Result<void> encode(Encoder&, const OomCodec&) { throw std::bad_alloc(); }
};
template <> struct cbor::Codec<BuggyCodec> {
    static Result<void> encode(Encoder&, const BuggyCodec&) { throw std::logic_error("bug"); }
};

static_assert(std::is_same_v<decltype(cbor::encode(1)), cbor::Result<std::vector<uint8_t>>>);

TEST(Encode, FreshVectorByDefault) {
    auto bytes = cbor::encode(42);
    ASSERT_EQ(outcome(bytes), "ok");
    EXPECT_EQ(to_hex(*bytes), "18 2a");
}

TEST(Encode, OtherOutputTypes) {
    auto custom = cbor::encode<MyBytes>(std::string("hi"));
    ASSERT_EQ(outcome(custom), "ok");
    EXPECT_EQ(to_hex(custom->bytes()), "62 68 69");

    auto bytes = cbor::encode<std::vector<std::byte>>(true);
    ASSERT_EQ(outcome(bytes), "ok");
    ASSERT_EQ(bytes->size(), 1u);
    EXPECT_EQ((*bytes)[0], std::byte{0xf5});
}

TEST(EncodeTo, AppendsAndReturnsTheBytesAppended) {
    std::vector<uint8_t> frame = {0x01};   // e.g. a message-type byte
    auto n = cbor::encode_to(std::string("hi"), frame);
    ASSERT_EQ(outcome(n), "ok");
    EXPECT_EQ(*n, 3u);   // not frame.size()
    EXPECT_EQ(to_hex(frame), "01 62 68 69");

    MyBytes out;
    auto m = cbor::encode_to(7, out);
    ASSERT_EQ(outcome(m), "ok");
    EXPECT_EQ(to_hex(out.bytes()), "07");
}

TEST(EncodeTo, AfterReserve) {
    std::vector<uint8_t> buf;
    buf.reserve(64);
    ASSERT_EQ(outcome(cbor::encode_to(std::vector<uint8_t>{1, 2}, buf)), "ok");
    EXPECT_EQ(to_hex(buf), "42 01 02");
}

// Any writable span is a fixed buffer, whatever its length: as_writable_span(SecureArray) gives
// one with a fixed length.
TEST(EncodeTo, FixedLengthWritableSpanIsAFixedBuffer) {
    uint8_t buf[4] = {};
    safeheron::sbuf::span<uint8_t, 4> s(buf);
    auto n = cbor::encode_to(500, s);
    ASSERT_EQ(outcome(n), "ok");
    EXPECT_EQ(*n, 3u);
    EXPECT_EQ(to_hex(std::vector<uint8_t>(buf, buf + 3)), "19 01 f4");
    auto m = cbor::encode_to(7, safeheron::sbuf::span<uint8_t, 4>(buf));   // a temporary
    ASSERT_EQ(outcome(m), "ok");
    EXPECT_EQ(*m, 1u);
}

TEST(EncodeTo, FixedBuffer) {
    uint8_t stack_buf[4] = {};
    auto m = cbor::encode_to(500, cbor::MutableByteView(stack_buf));
    ASSERT_EQ(outcome(m), "ok");
    EXPECT_EQ(*m, 3u);
    EXPECT_EQ(to_hex(std::vector<uint8_t>(stack_buf, stack_buf + 3)), "19 01 f4");

    // A null pointer with a non-zero size: invalid_view, nothing written to address 0.
    EXPECT_EQ(outcome(cbor::encode_to(1, cbor::MutableByteView(static_cast<uint8_t*>(nullptr), 16))), "invalid_view");

    uint8_t tiny[2];
    EXPECT_EQ(outcome(cbor::encode_to(500, cbor::MutableByteView(tiny))), "buffer_too_small");

    cbor::MutableByteView named(stack_buf);   // a named view is a fixed buffer too
    auto k = cbor::encode_to(7, named);
    ASSERT_EQ(outcome(k), "ok");
    EXPECT_EQ(*k, 1u);
    EXPECT_EQ(stack_buf[0], 0x07);

    const cbor::MutableByteView constant(stack_buf);   // and so is a const one
    ASSERT_EQ(outcome(cbor::encode_to(8, constant)), "ok");
    EXPECT_EQ(stack_buf[0], 0x08);
}

TEST(EncodeTo, ContainersWithAnyDataMember) {
    VoidDataBytes untyped;
    ASSERT_EQ(outcome(cbor::encode_to(500, untyped)), "ok");
    EXPECT_EQ(to_hex(untyped.bytes.bytes()), "19 01 f4");
    cbor::Encoder direct(untyped);
    ASSERT_TRUE(direct.encode_uint(9).has_value());
    EXPECT_EQ(to_hex(untyped.bytes.bytes()), "19 01 f4 09");
    auto fresh = cbor::encode<VoidDataBytes>(500);
    ASSERT_EQ(outcome(fresh), "ok");
    EXPECT_EQ(to_hex(fresh->bytes.bytes()), "19 01 f4");

    RefDataBytes by_reference;
    ASSERT_EQ(outcome(cbor::encode_to(7, by_reference)), "ok");
    cbor::Encoder enc(by_reference);
    ASSERT_TRUE(enc.encode_uint(8).has_value());
    EXPECT_EQ(to_hex(by_reference.storage), "07 08");
}

TEST(EncodeTo, ErrorsFromTheValue) {
    std::vector<uint8_t> out;
    const char* null_text = nullptr;
    EXPECT_EQ(outcome(cbor::encode_to(null_text, out)), "invalid_value");
    EXPECT_EQ(outcome(cbor::encode(std::string("\xff", 1))), "invalid_utf8");
}

// Through Codec<std::string_view>, as a struct's text field goes. libstdc++ only: MSVC's debug STL
// and a hardened libc++ already stop such a string_view at construction.
TEST(EncodeTo, NullTextWithSizeIsInvalidView) {
#if defined(__GLIBCXX__) && !defined(_GLIBCXX_ASSERTIONS)
    EXPECT_EQ(outcome(cbor::encode(std::string_view(nullptr, 3))), "invalid_view");
    EXPECT_EQ(outcome(cbor::encode(std::string_view())), "ok");   // empty: a valid ""
#else
    GTEST_SKIP() << "the standard library checks string_view's precondition itself";
#endif
}

TEST(Encode, BadAllocBecomesOutOfMemory) {
    std::vector<uint8_t> out;
    EXPECT_EQ(outcome(cbor::encode_to(OomCodec{}, out)), "out_of_memory");
    uint8_t buf[8];
    EXPECT_EQ(outcome(cbor::encode_to(OomCodec{}, cbor::MutableByteView(buf))), "out_of_memory");
    EXPECT_EQ(outcome(cbor::encode(OomCodec{})), "out_of_memory");

    ThrowsBadAlloc container;   // caught in the writer callback, not by the entry point
    EXPECT_EQ(outcome(cbor::encode_to(1, container)), "out_of_memory");
}

TEST(Encode, OtherExceptionsPropagate) {
    std::vector<uint8_t> out;
    EXPECT_THROW((void)cbor::encode_to(BuggyCodec{}, out), std::logic_error);
    EXPECT_THROW((void)cbor::encode(BuggyCodec{}), std::logic_error);
}

TEST(Encode, OutputParsesBack) {
    auto bytes = cbor::encode(std::vector<uint8_t>{0xde, 0xad});
    ASSERT_EQ(outcome(bytes), "ok");
    auto root = cbor::parse(*bytes);
    ASSERT_EQ(outcome(root), "ok");
    auto view = root->as_bytes_view();
    ASSERT_EQ(outcome(view), "ok");
    EXPECT_EQ(to_hex(std::vector<uint8_t>(view->begin(), view->end())), "de ad");
}

// A value that refers to the output's own storage (PITFALLS.md §3.1) is rejected and nothing
// is appended: the literal encode_to(x, x), and a field viewing bytes encoded earlier into the
// same container.
struct SignedPart {
    cbor::ByteView protected_bytes;
    uint64_t       counter = 0;
    static constexpr auto cbor_elements() {
        return std::make_tuple(cbor::element(&SignedPart::protected_bytes),
                               cbor::element(&SignedPart::counter));
    }
};

TEST(Encode, AValueReferringToTheOutputIsRejected) {
    std::vector<uint8_t> bytes(64, 0x41);
    bytes.shrink_to_fit();
    EXPECT_EQ(outcome(cbor::encode_to(bytes, bytes)), "input_overlaps_output");
    EXPECT_EQ(bytes, std::vector<uint8_t>(64, 0x41));

    // The view is still valid when the field is reached only because nothing reallocated in
    // between (reserve). Had the array head reallocated `out`, the view would already point into
    // freed memory, which cannot be told apart from unrelated memory: that case is the caller's
    // to avoid, not detected.
    std::vector<uint8_t> out;
    out.reserve(64);
    ASSERT_TRUE(cbor::encode_to(std::vector<uint8_t>{0xa0}, out).has_value());   // h'a0'
    const std::size_t before = out.size();
    const SignedPart part{cbor::ByteView(out.data(), out.size()), 7};
    EXPECT_EQ(outcome(cbor::encode_to(part, out)), "input_overlaps_output");
    EXPECT_EQ(out.size(), before + 1);   // only the array head was written before the field failed
}
