// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The byte views and the entry points that take bytes. ByteView and MutableByteView are
// secure-buffer's span; the span's own behavior is secure-buffer's to test. What is tested here:
// parse(), decode<T>() and Encoder::encode_bytes() take every kind of byte input, the same way,
// and parse() still refuses the temporaries whose view would dangle.
#include <gtest/gtest.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#include <secure-buffer/compat/span.h>
#include <secure-buffer/secure_bytes.h>
#include <cbor-codec/cbor.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;
namespace sb = safeheron::sbuf;
using cbor::detail::is_byte_container_v;

static_assert(std::is_same_v<cbor::ByteView, sb::span<const std::uint8_t>>);
static_assert(std::is_same_v<cbor::MutableByteView, sb::span<std::uint8_t>>);
// No container constructors: the entry points convert containers instead.
static_assert(!std::is_constructible_v<cbor::ByteView, std::vector<uint8_t>&>);
static_assert(!std::is_constructible_v<cbor::MutableByteView, std::vector<uint8_t>&>);

// Types that look like containers but are not byte containers. Each has only data() and size():
// asking about one must answer no, never fail to compile.
struct VoidData {
    const void* data() const { return nullptr; }
    std::size_t size() const { return 0; }
};
struct RefData {
    const uint8_t& data() const { return byte; }
    std::size_t size() const { return 1; }
    uint8_t byte = 0;
};
struct VoidSize {
    const uint8_t* data() const { return nullptr; }
    void size() const {}
};

// A contiguous uint8_t container, std::array included; not a span of any length (a view, taken
// by the ByteView overload), not a C array, not other elements, not the look-alikes above.
static_assert(is_byte_container_v<std::vector<uint8_t>&>);
static_assert(is_byte_container_v<const std::vector<uint8_t>&>);
static_assert(is_byte_container_v<sb::SecureBytes> && is_byte_container_v<std::array<uint8_t, 4>>);
static_assert(!is_byte_container_v<cbor::ByteView>);
static_assert(!is_byte_container_v<sb::span<const uint8_t, 4>>);
static_assert(!is_byte_container_v<cbor::MutableByteView> && !is_byte_container_v<uint8_t[4]>);
static_assert(!is_byte_container_v<std::string> && !is_byte_container_v<std::vector<char>>);
static_assert(!is_byte_container_v<std::vector<std::byte>> && !is_byte_container_v<VoidData>);
static_assert(!is_byte_container_v<RefData> && !is_byte_container_v<VoidSize>);
// No member of std::vector works on a volatile object: no, not a hard error.
static_assert(!is_byte_container_v<volatile std::vector<uint8_t>&>);

template <typename T, typename = void>
struct can_parse : std::false_type {};
template <typename T>
struct can_parse<T, std::void_t<decltype(cbor::parse(std::declval<T>()))>> : std::true_type {};
template <typename T, typename = void>
struct can_decode : std::false_type {};
template <typename T>
struct can_decode<T, std::void_t<decltype(cbor::decode<std::uint64_t>(std::declval<T>()))>>
    : std::true_type {};
template <typename T, typename = void>
struct can_encode_bytes : std::false_type {};
template <typename T>
struct can_encode_bytes<
    T, std::void_t<decltype(std::declval<cbor::Encoder&>().encode_bytes(std::declval<T>()))>>
    : std::true_type {};

using Array4 = std::array<uint8_t, 4>;
using Span4 = sb::span<const uint8_t, 4>;

// parse(): lvalue containers, arrays and spans of any length; never a temporary container or
// array (the view would dangle), std::array included.
static_assert(can_parse<std::vector<uint8_t>&>::value);
static_assert(can_parse<const std::vector<uint8_t>&>::value);
static_assert(can_parse<sb::SecureBytes&>::value && can_parse<Array4&>::value);
static_assert(can_parse<uint8_t (&)[4]>::value && can_parse<cbor::ByteView>::value);
static_assert(can_parse<cbor::ByteView&>::value && can_parse<cbor::MutableByteView>::value);
static_assert(can_parse<Span4>::value && can_parse<sb::span<uint8_t, 4>&>::value);
static_assert(!can_parse<std::vector<uint8_t>>::value && !can_parse<Array4>::value);
static_assert(!can_parse<const Array4>::value && !can_parse<uint8_t[4]>::value);
static_assert(!can_parse<std::string&>::value && !can_parse<std::vector<std::byte>&>::value);
static_assert(!can_parse<int>::value && !can_parse<VoidData&>::value);

// decode<T>(): the same, and temporaries too, since the result owns its data.
static_assert(can_decode<std::vector<uint8_t>&>::value);
static_assert(can_decode<const std::vector<uint8_t>&>::value);
static_assert(can_decode<sb::SecureBytes&>::value && can_decode<Array4&>::value);
static_assert(can_decode<uint8_t (&)[4]>::value && can_decode<cbor::ByteView>::value);
static_assert(can_decode<cbor::MutableByteView>::value && can_decode<Span4>::value);
static_assert(can_decode<std::vector<uint8_t>>::value && can_decode<Array4>::value);
static_assert(!can_decode<std::string&>::value && !can_decode<std::vector<std::byte>&>::value);

// encode_bytes(): consumed at once, so temporaries are fine.
static_assert(can_encode_bytes<std::vector<uint8_t>>::value);
static_assert(can_encode_bytes<cbor::ByteView>::value);
static_assert(can_encode_bytes<Span4>::value && can_encode_bytes<uint8_t (&)[4]>::value);
static_assert(can_encode_bytes<sb::SecureBytes&>::value && !can_encode_bytes<std::string&>::value);

TEST(ByteView, EachInputGivesTheSameBytes) {
    const std::vector<uint8_t> vec = {0x18, 0x2a};
    const sb::SecureBytes secure(vec.begin(), vec.end());
    const std::array<uint8_t, 2> arr = {0x18, 0x2a};
    const uint8_t c_array[2] = {0x18, 0x2a};
    const sb::span<const uint8_t, 2> fixed(c_array);
    const cbor::ByteView pointer_and_length(c_array, 2);
    auto check = [](const auto& input) {
        auto root = cbor::parse(input);
        ASSERT_EQ(outcome(root), "ok");
        EXPECT_EQ(*root->as_uint(), 42u);
        auto value = cbor::decode<std::uint64_t>(input);
        ASSERT_EQ(outcome(value), "ok");
        EXPECT_EQ(*value, 42u);
        std::vector<uint8_t> out;
        cbor::Encoder enc(out);
        ASSERT_EQ(outcome(enc.encode_bytes(input)), "ok");
        ASSERT_EQ(outcome(enc.finish()), "ok");
        EXPECT_EQ(to_hex(out), "42 18 2a");
    };
    check(vec);
    check(secure);
    check(arr);
    check(c_array);
    check(fixed);
    check(pointer_and_length);
}

// An empty container may hand out a null data(): that is an empty input, not an invalid view.
TEST(ByteView, EmptyContainersAreNotInvalidView) {
    const std::vector<uint8_t> empty;
    EXPECT_EQ(outcome(cbor::parse(empty)), "truncated");
    EXPECT_EQ(outcome(cbor::parse(empty)), outcome(cbor::parse(cbor::ByteView())));
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    ASSERT_EQ(outcome(enc.encode_bytes(empty)), "ok");
    ASSERT_EQ(outcome(enc.finish()), "ok");
    EXPECT_EQ(to_hex(out), "40");
}

struct ThrowingSize {
    const uint8_t* data() const { return nullptr; }
    std::size_t size() const { throw std::runtime_error("size"); }
};

// The container overloads are not noexcept: a container's exception reaches the caller.
TEST(ByteView, ContainerExceptionsPropagate) {
    const ThrowingSize c;
    EXPECT_THROW((void)cbor::parse(c), std::runtime_error);
}

// A container whose const and non-const data() differ, as a copy-on-write container's would
// (the non-const one may detach): the entry points read through the const one.
struct TwoFacedData {
    const uint8_t* data() const { return shared; }
    uint8_t* data() { return own; }
    std::size_t size() const { return 2; }
    const uint8_t shared[2] = {1, 2};
    uint8_t own[2] = {3, 4};
};

TEST(ByteView, ReadsThroughConstData) {
    TwoFacedData c;
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    ASSERT_EQ(outcome(enc.encode_bytes(c)), "ok");
    ASSERT_EQ(outcome(enc.finish()), "ok");
    EXPECT_EQ(to_hex(out), "42 01 02");
}
