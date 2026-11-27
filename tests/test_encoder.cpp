// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Encoder at the top level: primitives, output modes, the one-item rule, sticky failure
// (USAGE.md §4.4).
#include <gtest/gtest.h>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <cbor-codec/encoder.h>
#include <cbor-codec/format_error.h>
#include <cbor-codec/parse.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;

namespace {

// Encodes one top-level item with `write`. Returns its bytes as hex, or "error: <code>" for the
// first error. Also checks that finish() reports exactly the bytes written and that parse()
// accepts them.
template <typename Write>
std::string one(Write write) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    if (auto r = write(enc); !r) return std::string("error: ") + cbor::to_string(r.error().code);
    auto n = enc.finish();
    if (!n) return std::string("error: ") + cbor::to_string(n.error().code);
    EXPECT_EQ(*n, out.size());
    EXPECT_TRUE(cbor::parse(out).has_value()) << to_hex(out);
    return to_hex(out);
}

struct AppendBuffer {
    std::vector<uint8_t> bytes;
    void append(const uint8_t* p, std::size_t n) { bytes.insert(bytes.end(), p, p + n); }
};
// Throws std::bad_alloc on its first append only, then appends normally.
struct ThrowsOnce {
    std::vector<uint8_t> bytes;
    int calls = 0;
    void append(const uint8_t* p, std::size_t n) {
        if (++calls == 1) throw std::bad_alloc();
        bytes.insert(bytes.end(), p, p + n);
    }
};
// Throws std::bad_alloc on its first append, anything else on every later one.
struct ThrowsBadAllocThenOther {
    int calls = 0;
    void append(const uint8_t*, std::size_t) {
        if (++calls == 1) throw std::bad_alloc();
        throw std::runtime_error("disk full");
    }
};
struct ThrowsBadAlloc {
    void append(const uint8_t*, std::size_t) { throw std::bad_alloc(); }
};
// Append containers whose data() is not a pointer to bytes: accepted, just not checked for
// overlapping input.
struct Opaque;   // never defined
struct OpaqueData {
    std::vector<uint8_t> bytes;
    void append(const uint8_t* p, std::size_t n) { bytes.insert(bytes.end(), p, p + n); }
    const Opaque* data() const { return nullptr; }
    std::size_t size() const { return bytes.size(); }
};
struct ViewData {
    std::vector<uint8_t> bytes;
    void append(const uint8_t* p, std::size_t n) { bytes.insert(bytes.end(), p, p + n); }
    cbor::ByteView data() const { return cbor::ByteView(bytes.data(), bytes.size()); }
    std::size_t size() const { return bytes.size(); }
};
struct ThrowsOther {
    void append(const uint8_t*, std::size_t) { throw std::runtime_error("disk full"); }
};

}  // namespace

TEST(Encoder, UnsignedShortestForm) {
    struct Case { uint64_t value; const char* hex; };
    const Case cases[] = {
        {0, "00"}, {23, "17"}, {24, "18 18"}, {255, "18 ff"}, {256, "19 01 00"},
        {65535, "19 ff ff"}, {65536, "1a 00 01 00 00"}, {4294967295u, "1a ff ff ff ff"},
        {4294967296u, "1b 00 00 00 01 00 00 00 00"},
        {std::numeric_limits<uint64_t>::max(), "1b ff ff ff ff ff ff ff ff"},
    };
    for (const auto& c : cases) {
        EXPECT_EQ(one([&](cbor::Encoder& e) { return e.encode_uint(c.value); }), c.hex);
    }
}

TEST(Encoder, SignedShortestForm) {
    struct Case { int64_t value; const char* hex; };
    const Case cases[] = {
        {0, "00"}, {-1, "20"}, {-24, "37"}, {-25, "38 18"}, {-256, "38 ff"}, {-257, "39 01 00"},
        {std::numeric_limits<int64_t>::min(), "3b 7f ff ff ff ff ff ff ff"},
        {std::numeric_limits<int64_t>::max(), "1b 7f ff ff ff ff ff ff ff"},
    };
    for (const auto& c : cases) {
        EXPECT_EQ(one([&](cbor::Encoder& e) { return e.encode_int(c.value); }), c.hex);
    }
}

TEST(Encoder, SimpleValues) {
    EXPECT_EQ(one([](cbor::Encoder& e) { return e.encode_bool(true); }), "f5");
    EXPECT_EQ(one([](cbor::Encoder& e) { return e.encode_bool(false); }), "f4");
    EXPECT_EQ(one([](cbor::Encoder& e) { return e.encode_null(); }), "f6");
    EXPECT_EQ(one([](cbor::Encoder& e) { return e.encode_undefined(); }), "f7");
}

TEST(Encoder, TextAndBytes) {
    EXPECT_EQ(one([](cbor::Encoder& e) { return e.encode_text("alice"); }),
              "65 61 6c 69 63 65");
    EXPECT_EQ(one([](cbor::Encoder& e) { return e.encode_text(std::string_view{}); }), "60");
    EXPECT_EQ(one([](cbor::Encoder& e) { return e.encode_bytes(hex("01 02 03")); }),
              "43 01 02 03");
    EXPECT_EQ(one([](cbor::Encoder& e) { return e.encode_bytes(cbor::ByteView{}); }), "40");
    const std::string long_text(24, 'x');   // length 24 needs the one-byte length form
    EXPECT_EQ(one([&](cbor::Encoder& e) { return e.encode_text(long_text); }).substr(0, 5), "78 18");
}

TEST(Encoder, TagAndTaggedValueAreOneItem) {
    EXPECT_EQ(one([](cbor::Encoder& e) -> cbor::Result<void> {
                  if (auto r = e.encode_tag(1); !r) return r;
                  return e.encode_uint(1431027667);
              }),
              "c1 1a 55 4b bf d3");
    EXPECT_EQ(one([](cbor::Encoder& e) -> cbor::Result<void> {
                  if (auto r = e.encode_tag(55799); !r) return r;
                  return e.encode_null();
              }),
              "d9 d9 f7 f6");
}

TEST(Encoder, AppendsAfterExistingContent) {
    std::vector<uint8_t> out = {0xee};
    cbor::Encoder enc(out);
    ASSERT_TRUE(enc.encode_uint(42).has_value());
    auto n = enc.finish();
    ASSERT_TRUE(n.has_value());
    EXPECT_EQ(*n, 2u);   // bytes this Encoder wrote, not out.size()
    EXPECT_EQ(to_hex(out), "ee 18 2a");
}

TEST(Encoder, AppendInterfaceContainer) {
    AppendBuffer out;
    cbor::Encoder enc(out);
    ASSERT_TRUE(enc.encode_bytes(hex("01")).has_value());
    auto n = enc.finish();
    ASSERT_TRUE(n.has_value());
    EXPECT_EQ(*n, 2u);
    EXPECT_EQ(to_hex(out.bytes), "41 01");
}

TEST(Encoder, ExactlyOneTopLevelItem) {
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        auto f = enc.finish();   // no item at all
        ASSERT_FALSE(f.has_value());
        EXPECT_EQ(outcome(f), "encoder_misuse");
    }
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        ASSERT_TRUE(enc.encode_uint(1).has_value());
        auto r = enc.encode_uint(2);   // a second item is refused at once and not written
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(outcome(r), "encoder_misuse");
        EXPECT_EQ(to_hex(out), "01");
    }
    {
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        ASSERT_TRUE(enc.encode_tag(1).has_value());   // a tag alone is not an item
        auto f = enc.finish();
        ASSERT_FALSE(f.has_value());
        EXPECT_EQ(outcome(f), "encoder_misuse");
    }
}

TEST(Encoder, FinishedEncoderRefusesEverything) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    ASSERT_TRUE(enc.encode_uint(1).has_value());
    ASSERT_TRUE(enc.finish().has_value());
    EXPECT_EQ(outcome(enc.encode_uint(2)), "encoder_misuse");
    EXPECT_EQ(outcome(enc.finish()), "encoder_misuse");
    EXPECT_EQ(to_hex(out), "01");
}

TEST(Encoder, InvalidUtf8WritesNothingAndTheErrorSticks) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto r = enc.encode_text(std::string("\xff", 1));
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(outcome(r), "invalid_utf8");
    EXPECT_EQ(r.error().offset, 0u);
    EXPECT_TRUE(out.empty());

    auto again = enc.encode_uint(1);
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(outcome(again), "invalid_utf8");
    EXPECT_EQ(outcome(enc.finish()), "invalid_utf8");
    EXPECT_TRUE(out.empty());
}

TEST(Encoder, FixedBuffer) {
    uint8_t buf[3] = {0xaa, 0xaa, 0xaa};
    cbor::Encoder enc{cbor::MutableByteView(buf)};
    ASSERT_TRUE(enc.encode_uint(500).has_value());
    auto n = enc.finish();
    ASSERT_TRUE(n.has_value());
    EXPECT_EQ(*n, 3u);
    EXPECT_EQ(to_hex(std::vector<uint8_t>(buf, buf + 3)), "19 01 f4");
}

// Any writable span is a fixed buffer, whatever its length.
TEST(Encoder, FixedLengthWritableSpanIsAFixedBuffer) {
    uint8_t buf[4] = {};
    safeheron::sbuf::span<uint8_t, 4> named(buf);
    cbor::Encoder enc(named);
    ASSERT_TRUE(enc.encode_uint(1).has_value());
    ASSERT_EQ(outcome(enc.finish()), "ok");
    EXPECT_EQ(buf[0], 0x01);
}

// A const MutableByteView lvalue is a fixed buffer too. The container constructor would bind
// it by reference (Container = const MutableByteView); its constraint must still turn it down.
TEST(Encoder, NamedMutableByteViewIsAFixedBuffer) {
    uint8_t buf[4] = {};
    cbor::MutableByteView named(buf);
    cbor::Encoder enc(named);
    ASSERT_TRUE(enc.encode_uint(1).has_value());
    ASSERT_EQ(outcome(enc.finish()), "ok");
    EXPECT_EQ(buf[0], 0x01);

    const cbor::MutableByteView constant(buf);   // a const one too
    cbor::Encoder enc2{constant};
    ASSERT_TRUE(enc2.encode_uint(2).has_value());
    ASSERT_EQ(outcome(enc2.finish()), "ok");
    EXPECT_EQ(buf[0], 0x02);
}

TEST(Encoder, FixedBufferTooSmall) {
    uint8_t buf[2];
    cbor::Encoder enc{cbor::MutableByteView(buf)};
    auto r = enc.encode_uint(500);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(outcome(r), "buffer_too_small");
    EXPECT_EQ(outcome(enc.finish()), "buffer_too_small");

    uint8_t small[2];   // the header fits, the payload does not
    cbor::Encoder text{cbor::MutableByteView(small)};
    EXPECT_EQ(outcome(text.encode_text("alice")), "buffer_too_small");

    cbor::Encoder empty{cbor::MutableByteView()};
    EXPECT_EQ(outcome(empty.encode_null()), "buffer_too_small");
}

// Input that refers to the output target's storage (PITFALLS.md §3.1): TinyCBOR writes the length
// head before the content, and a growable container may reallocate in between. Detected overlaps
// are rejected before anything is written, and the failure is sticky.
TEST(Encoder, InputOverlappingAGrowableOutputIsRejected) {
    std::vector<uint8_t> out = {0x01, 0x02, 0x03, 0x04};
    out.shrink_to_fit();   // the next append reallocates
    cbor::Encoder enc(out);
    EXPECT_EQ(outcome(enc.encode_bytes(cbor::ByteView(out.data() + 1, 2))), "input_overlaps_output");
    EXPECT_EQ(out, (std::vector<uint8_t>{0x01, 0x02, 0x03, 0x04}));
    EXPECT_EQ(outcome(enc.finish()), "input_overlaps_output");

    std::vector<uint8_t> text_out = {'a', 'b', 'c'};
    cbor::Encoder text(text_out);
    const std::string_view inside(reinterpret_cast<const char*>(text_out.data()), text_out.size());
    EXPECT_EQ(outcome(text.encode_text(inside)), "input_overlaps_output");
    EXPECT_EQ(text_out.size(), 3u);

    // The overlap is checked before UTF-8, so it is what invalid text inside the output reports.
    std::vector<uint8_t> invalid_out = {0xff};
    cbor::Encoder invalid(invalid_out);
    const std::string_view bad(reinterpret_cast<const char*>(invalid_out.data()), 1);
    EXPECT_EQ(outcome(invalid.encode_text(bad)), "input_overlaps_output");
}

TEST(Encoder, ContainersWhoseDataIsNotBytesStillWork) {
    OpaqueData opaque;
    cbor::Encoder a(opaque);
    ASSERT_TRUE(a.encode_bytes(hex("01")).has_value());
    EXPECT_EQ(to_hex(opaque.bytes), "41 01");

    ViewData view;
    cbor::Encoder b(view);
    ASSERT_TRUE(b.encode_bytes(hex("02")).has_value());
    EXPECT_EQ(to_hex(view.bytes), "41 02");
}

TEST(Encoder, InputOverlappingAFixedBufferIsRejected) {
    uint8_t buf[16] = {};
    cbor::Encoder enc{cbor::MutableByteView(buf)};
    EXPECT_EQ(outcome(enc.encode_bytes(cbor::ByteView(buf + 4, 4))), "input_overlaps_output");
    EXPECT_EQ(to_hex(std::vector<uint8_t>(buf, buf + 16)), to_hex(std::vector<uint8_t>(16, 0)));

    uint8_t text_buf[16] = {'x', 'y'};
    cbor::Encoder text{cbor::MutableByteView(text_buf)};
    const std::string_view inside(reinterpret_cast<const char*>(text_buf), 2);
    EXPECT_EQ(outcome(text.encode_text(inside)), "input_overlaps_output");
}

// Memory right next to the output is not part of it.
TEST(Encoder, InputNextToAFixedBufferIsAccepted) {
    uint8_t mem[24] = {};
    for (int i = 0; i < 24; ++i) mem[i] = static_cast<uint8_t>(i);
    {   // input just after the buffer
        cbor::Encoder enc{cbor::MutableByteView(mem, 8)};
        ASSERT_TRUE(enc.encode_bytes(cbor::ByteView(mem + 8, 2)).has_value());
        auto n = enc.finish();
        ASSERT_TRUE(n.has_value());
        EXPECT_EQ(to_hex(std::vector<uint8_t>(mem, mem + *n)), "42 08 09");
    }
    {   // input just before the buffer
        cbor::Encoder enc{cbor::MutableByteView(mem + 12, 12)};
        ASSERT_TRUE(enc.encode_bytes(cbor::ByteView(mem + 10, 2)).has_value());
        auto n = enc.finish();
        ASSERT_TRUE(n.has_value());
        EXPECT_EQ(to_hex(std::vector<uint8_t>(mem + 12, mem + 12 + *n)), "42 0a 0b");
    }
}

// An empty payload may carry a null data pointer; it must not reach TinyCBOR's memcpy (UBSan).
TEST(Encoder, EmptyPayloadsInAFixedBuffer) {
    uint8_t buf[1] = {0xaa};
    cbor::Encoder enc{cbor::MutableByteView(buf)};
    ASSERT_TRUE(enc.encode_bytes(cbor::ByteView{}).has_value());
    auto n = enc.finish();
    ASSERT_TRUE(n.has_value());
    EXPECT_EQ(*n, 1u);
    EXPECT_EQ(buf[0], 0x40);

    uint8_t buf2[1] = {0xaa};
    cbor::Encoder enc2{cbor::MutableByteView(buf2)};
    ASSERT_TRUE(enc2.encode_text(std::string_view{}).has_value());
    auto n2 = enc2.finish();
    ASSERT_TRUE(n2.has_value());
    EXPECT_EQ(*n2, 1u);
    EXPECT_EQ(buf2[0], 0x60);
}

TEST(Encoder, ContainerExceptionsBecomeErrors) {
    ThrowsBadAlloc a;
    cbor::Encoder ea(a);
    EXPECT_EQ(outcome(ea.encode_uint(1)), "out_of_memory");
    EXPECT_EQ(outcome(ea.finish()), "out_of_memory");

    ThrowsOther b;
    cbor::Encoder eb(b);
    EXPECT_EQ(outcome(eb.encode_text("x")), "output_error");
}

// TinyCBOR ignores an out-of-memory on a string's length header and still hands over the
// payload; the Encoder must see the failed header through its own sink, not the engine's return
// code, and the payload must not reach the container.
TEST(Encoder, AContainerThatThrowsOnceFailsTheWrite) {
    ThrowsOnce text_out;
    cbor::Encoder text(text_out);
    EXPECT_EQ(outcome(text.encode_text("hello")), "out_of_memory");
    EXPECT_EQ(outcome(text.finish()), "out_of_memory");
    EXPECT_EQ(text_out.calls, 1);
    EXPECT_TRUE(text_out.bytes.empty());

    ThrowsOnce bytes_out;
    cbor::Encoder bytes(bytes_out);
    EXPECT_EQ(outcome(bytes.encode_bytes(hex("01 02"))), "out_of_memory");
    EXPECT_EQ(bytes_out.calls, 1);
    EXPECT_TRUE(bytes_out.bytes.empty());

    ThrowsOnce array_out;
    cbor::Encoder array(array_out);
    EXPECT_EQ(outcome(array.start_array(1)), "out_of_memory");
}

// The same path with a container that would throw something else on the payload: the first
// error, out_of_memory, is the one reported.
TEST(Encoder, TheFirstContainerErrorIsKept) {
    ThrowsBadAllocThenOther out;
    cbor::Encoder enc(out);
    EXPECT_EQ(outcome(enc.encode_bytes(hex("01 02"))), "out_of_memory");
    EXPECT_EQ(outcome(enc.finish()), "out_of_memory");
    EXPECT_EQ(out.calls, 1);
}

// A null pointer with a non-zero size breaks the views' precondition. The Encoder reports it as
// invalid_view (and stays failed) instead of reading from or writing to address 0.
TEST(Encoder, NullBytesWithSizeIsInvalidView) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    EXPECT_EQ(outcome(enc.encode_bytes(cbor::ByteView(static_cast<const uint8_t*>(nullptr), 3))), "invalid_view");
    EXPECT_EQ(outcome(enc.finish()), "invalid_view");
    EXPECT_TRUE(out.empty());
}

// MSVC's debug STL and a hardened libc++ already stop such a string_view at construction, so the
// test runs on libstdc++ only, which does not check.
TEST(Encoder, NullTextWithSizeIsInvalidView) {
#if defined(__GLIBCXX__) && !defined(_GLIBCXX_ASSERTIONS)
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    EXPECT_EQ(outcome(enc.encode_text(std::string_view(nullptr, 3))), "invalid_view");
    EXPECT_EQ(outcome(enc.finish()), "invalid_view");
    EXPECT_TRUE(out.empty());
#else
    GTEST_SKIP() << "the standard library checks string_view's precondition itself";
#endif
}

TEST(Encoder, NullFixedBufferWithSizeIsInvalidView) {
    cbor::Encoder enc{cbor::MutableByteView(static_cast<uint8_t*>(nullptr), 16)};
    EXPECT_EQ(outcome(enc.encode_uint(1)), "invalid_view");
    EXPECT_EQ(outcome(enc.finish()), "invalid_view");
}
