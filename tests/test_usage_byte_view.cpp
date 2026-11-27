// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Byte views in use, one test per use; C++20 code with std::span is in tests/consumer.
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <secure-buffer/secure_array.h>
#include <secure-buffer/secure_utils.h>
#include <cbor-codec/cbor.h>

#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;

namespace {

// Stands in for secure-buffer-cpp's SecureBytes: a vector of bytes with its own allocator.
template <typename T>
struct OtherAllocator {
    using value_type = T;
    OtherAllocator() = default;
    template <typename U>
    OtherAllocator(const OtherAllocator<U>&) noexcept {}
    T* allocate(std::size_t n) { return std::allocator<T>{}.allocate(n); }
    void deallocate(T* p, std::size_t n) noexcept { std::allocator<T>{}.deallocate(p, n); }
    friend bool operator==(OtherAllocator, OtherAllocator) noexcept { return true; }
    friend bool operator!=(OtherAllocator, OtherAllocator) noexcept { return false; }
};
using SecureBytes = std::vector<uint8_t, OtherAllocator<uint8_t>>;

struct Msg {
    uint64_t id = 0;
    std::string name;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Msg::id), cbor::field<2>(&Msg::name));
    }
};

const char* const kMsgHex = "a2 01 18 2a 02 65 61 6c 69 63 65";   // {1: 42, 2: "alice"}

SecureBytes receive_secure() {
    auto bytes = hex(kMsgHex);
    return SecureBytes(bytes.begin(), bytes.end());
}

// --- What must not compile, where the rejection happens in overload resolution
// (deleted overloads, constructor constraints). The rejections inside function bodies (a C array
// or a std::array passed to encode_to as output; a std::span<uint8_t> takes the same path) are
// compile-fail tests: compile_fail_c_array_as_container and compile_fail_std_array_as_container
// in tests/CMakeLists.txt.

template <typename Input, typename = void>
struct can_parse : std::false_type {};
template <typename Input>
struct can_parse<Input, std::void_t<decltype(cbor::parse(std::declval<Input>()))>> : std::true_type {};
static_assert(can_parse<std::vector<uint8_t>&>::value);   // the checks themselves work
static_assert(!can_parse<std::vector<uint8_t>>::value);   // the view would dangle at once
static_assert(!can_parse<SecureBytes>::value);

template <typename Input, typename = void>
struct can_decode : std::false_type {};
template <typename Input>
struct can_decode<Input, std::void_t<decltype(cbor::decode<Msg>(std::declval<Input>()))>>
    : std::true_type {};
static_assert(can_decode<std::vector<uint8_t>>::value);    // a temporary is fine for decode
static_assert(!can_decode<std::string>::value);            // char elements, not bytes
static_assert(!can_decode<std::vector<char>>::value);
static_assert(!can_decode<std::vector<std::byte>>::value); // std::byte containers: not supported

template <typename Output, typename = void>
struct can_encode_to : std::false_type {};
template <typename Output>
struct can_encode_to<Output, std::void_t<decltype(cbor::encode_to(1, std::declval<Output>()))>>
    : std::true_type {};
static_assert(can_encode_to<std::vector<uint8_t>&>::value);
static_assert(!can_encode_to<std::vector<uint8_t>>::value);   // output into a temporary is lost

// MutableByteView: no temporaries, nothing read-only.
static_assert(!std::is_constructible_v<cbor::MutableByteView, std::vector<uint8_t>&&>);
static_assert(!std::is_constructible_v<cbor::MutableByteView, const std::vector<uint8_t>&>);
static_assert(!std::is_constructible_v<cbor::MutableByteView, cbor::ByteView>);

// Pointer + length: the span's constructor is implicit, so parse({p, n}) compiles.
template <typename Pointer, typename = void>
struct can_parse_braced : std::false_type {};
template <typename Pointer>
struct can_parse_braced<
    Pointer, std::void_t<decltype(cbor::parse({std::declval<Pointer>(), std::size_t{}}))>>
    : std::true_type {};
static_assert(can_parse_braced<const uint8_t*>::value);

// The views are secure-buffer's span: indexing and slicing come with it.
template <typename View, typename = void>
struct has_index : std::false_type {};
template <typename View>
struct has_index<View, std::void_t<decltype(std::declval<View>()[0])>> : std::true_type {};
template <typename View, typename = void>
struct has_first : std::false_type {};
template <typename View>
struct has_first<View, std::void_t<decltype(std::declval<View>().first(1))>> : std::true_type {};
template <typename View, typename = void>
struct has_subspan : std::false_type {};
template <typename View>
struct has_subspan<View, std::void_t<decltype(std::declval<View>().subspan(1))>> : std::true_type {};
static_assert(has_index<std::vector<uint8_t>>::value);
static_assert(has_index<cbor::ByteView>::value && has_index<cbor::MutableByteView>::value);
static_assert(has_first<cbor::ByteView>::value && has_subspan<cbor::ByteView>::value);

}  // namespace

// Decoding and parsing.
TEST(UsageByteView, Input) {
    SecureBytes wire = receive_secure();
    auto msg = cbor::decode<Msg>(wire);
    ASSERT_EQ(outcome(msg), "ok");
    EXPECT_EQ(msg->id, 42u);
    EXPECT_EQ(msg->name, "alice");
    auto root = cbor::parse(wire);
    ASSERT_EQ(outcome(root), "ok");
    EXPECT_EQ(root->type(), cbor::ItemType::map);

    auto msg2 = cbor::decode<Msg>(receive_secure());   // a temporary container
    ASSERT_EQ(outcome(msg2), "ok");
    EXPECT_EQ(msg2->name, "alice");

    auto msg3 = cbor::decode<Msg>(cbor::ByteView(wire.data(), wire.size()));   // pointer + length
    ASSERT_EQ(outcome(msg3), "ok");
    EXPECT_EQ(msg3->id, 42u);

    uint8_t raw[] = {0x18, 0x2a};
    auto root4 = cbor::parse(raw);
    ASSERT_EQ(outcome(root4), "ok");
    EXPECT_EQ(*root4->as_uint(), 42u);
    std::array<uint8_t, 2> arr_in = {0x18, 0x2a};
    auto root5 = cbor::parse(arr_in);
    ASSERT_EQ(outcome(root5), "ok");
    EXPECT_EQ(*root5->as_uint(), 42u);
}

// Encoding into containers and fixed buffers.
TEST(UsageByteView, Output) {
    const Msg msg{42, "alice"};
    auto bytes = cbor::encode(msg);
    ASSERT_EQ(outcome(bytes), "ok");
    EXPECT_EQ(to_hex(*bytes), kMsgHex);
    auto secret = cbor::encode<SecureBytes>(msg);
    ASSERT_EQ(outcome(secret), "ok");
    EXPECT_EQ(to_hex(std::vector<uint8_t>(secret->begin(), secret->end())), kMsgHex);

    SecureBytes frame = {0x01};   // a header byte, then the message appended
    auto n1 = cbor::encode_to(msg, frame);
    ASSERT_EQ(outcome(n1), "ok");
    EXPECT_EQ(*n1, 11u);
    EXPECT_EQ(frame.size(), 12u);
    EXPECT_EQ(frame[0], 0x01);

    uint8_t buf[256] = {};
    auto n2 = cbor::encode_to(msg, cbor::MutableByteView(buf));                 // C array
    ASSERT_EQ(outcome(n2), "ok");
    EXPECT_EQ(to_hex(std::vector<uint8_t>(buf, buf + *n2)), kMsgHex);
    uint8_t other[64] = {};
    auto n3 = cbor::encode_to(msg, cbor::MutableByteView(other, sizeof other));   // pointer + length
    ASSERT_EQ(outcome(n3), "ok");
    EXPECT_EQ(*n3, 11u);
    std::array<uint8_t, 256> arr{};
    auto n4 = cbor::encode_to(msg, cbor::MutableByteView(arr));                 // std::array
    ASSERT_EQ(outcome(n4), "ok");
    EXPECT_EQ(arr[0], 0xa2);
    std::vector<uint8_t> scratch(256, 0xff);
    // overwrite, not append
    auto n5 = cbor::encode_to(msg, cbor::MutableByteView(scratch.data(), scratch.size()));
    ASSERT_EQ(outcome(n5), "ok");
    EXPECT_EQ(scratch.size(), 256u);
    EXPECT_EQ(to_hex(std::vector<uint8_t>(scratch.begin(), scratch.begin() + *n5)), kMsgHex);
    EXPECT_EQ(scratch[*n5], 0xff);

    auto root6 = cbor::parse(cbor::ByteView(buf, *n2));   // parse what was written
    ASSERT_EQ(outcome(root6), "ok");
    EXPECT_EQ(root6->type(), cbor::ItemType::map);
}

// The Encoder with either target, and encode_bytes() with any contiguous bytes.
TEST(UsageByteView, Encoder) {
    SecureBytes frame;
    cbor::Encoder e1(frame);
    ASSERT_TRUE(e1.encode_uint(7).has_value());
    ASSERT_EQ(outcome(e1.finish()), "ok");
    EXPECT_EQ(frame.size(), 1u);

    uint8_t buf[16] = {};
    cbor::Encoder e2{cbor::MutableByteView(buf)};   // braces: with parentheses this declares a function
    ASSERT_TRUE(e2.encode_uint(1).has_value());
    auto n = e2.finish();
    ASSERT_EQ(outcome(n), "ok");
    EXPECT_EQ(*n, 1u);
    EXPECT_EQ(buf[0], 0x01);

    const SecureBytes wire = receive_secure();
    std::vector<uint8_t> out;
    cbor::Encoder e3(out);
    ASSERT_TRUE(e3.encode_bytes(wire).has_value());   // a container converts to ByteView
    ASSERT_EQ(outcome(e3.finish()), "ok");
    EXPECT_EQ(out[0], 0x4b);   // byte string of 11 bytes
    std::vector<uint8_t> out2;
    cbor::Encoder e4(out2);
    ASSERT_TRUE(e4.encode_bytes(cbor::ByteView(wire.data(), 2)).has_value());
    ASSERT_EQ(outcome(e4.finish()), "ok");
    EXPECT_EQ(to_hex(out2), "42 a2 01");
}

// Zero-copy bytes out of a parsed item.
TEST(UsageByteView, BytesView) {
    const auto input = hex("43 01 02 03");
    auto root = cbor::parse(input);
    ASSERT_EQ(outcome(root), "ok");
    auto field = root->as_bytes_view();
    ASSERT_EQ(outcome(field), "ok");
    EXPECT_EQ(field->data(), input.data() + 1);   // points into the input
    SecureBytes copy(field->begin(), field->end());
    EXPECT_EQ(copy.size(), 3u);
    EXPECT_EQ(copy[2], 0x03);
    uint8_t dst[3] = {};
    std::memcpy(dst, field->data(), field->size());
    EXPECT_EQ(dst[0], 0x01);
}

namespace {

struct Envelope {
    uint64_t kind = 0;
    cbor::ByteView payload;   // refers to bytes owned elsewhere
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Envelope::kind), cbor::field<2>(&Envelope::payload));
    }
};

}  // namespace

// A zero-copy byte field, encode-only.
// USAGE §6.5: the views are sbuf::span, passed between the two libraries as they are.
TEST(UsageByteView, SecureArrayInterop) {
    namespace sbuf = safeheron::sbuf;
    sbuf::SecureArray<uint8_t, 2> seed;
    seed[0] = 0x18;
    seed[1] = 0x2a;
    std::vector<uint8_t> wire;
    {
        cbor::Encoder enc(wire);
        ASSERT_EQ(outcome(enc.encode_bytes(as_span(seed))), "ok");   // a fixed-length span
        ASSERT_EQ(outcome(enc.finish()), "ok");
    }
    EXPECT_EQ(to_hex(wire), "42 18 2a");

    sbuf::SecureArray<uint8_t, 4> frame;
    auto n = cbor::encode_to(7, as_writable_span(frame));   // a fixed buffer of fixed length
    ASSERT_EQ(outcome(n), "ok");
    EXPECT_EQ(frame[0], 0x07);

    auto root = cbor::parse(wire);
    ASSERT_EQ(outcome(root), "ok");
    auto field = root->as_bytes_view();
    ASSERT_EQ(outcome(field), "ok");
    EXPECT_TRUE(sbuf::constant_time_equal(*field, as_span(seed)));
}

TEST(UsageByteView, Field) {
    const std::vector<uint8_t> body = {0xde, 0xad};
    const Envelope env{1, cbor::ByteView(body.data(), body.size())};
    auto out = cbor::encode(env);
    ASSERT_EQ(outcome(out), "ok");
    EXPECT_EQ(to_hex(*out), "a2 01 01 02 42 de ad");
}
