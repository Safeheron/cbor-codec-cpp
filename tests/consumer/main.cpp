// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Compiled as C++20 against the C++17-built library: both sides see the same ByteView type
// (secure-buffer's span), with no macro involved, so parse(ByteView) links. Goes through the
// umbrella header and iterates an array, so the views and their iterators are compiled as C++20
// too, and so is a struct mapped with cbor_fields(). std_span_interop() is C++20 code with
// std::span: the library does not single out std::span, and these all hold by the general rules.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <string>
#include <tuple>
#include <vector>
#include <cbor-codec/cbor.h>

struct Point {
    int64_t     x = 0;
    std::string label;
    static constexpr auto cbor_fields() {
        return std::make_tuple(safeheron::cbor::field<1>(&Point::x),
                               safeheron::cbor::field<2>(&Point::label));
    }
};

namespace cbor = safeheron::cbor;

// The two adapters USAGE recommends to downstream C++20 code.
// Views and lvalues only: a temporary container would be gone before parse()'s result is used.
template <std::ranges::contiguous_range R>
    requires std::ranges::borrowed_range<R>
cbor::ByteView cbor_in(R&& r) { return cbor::ByteView(std::ranges::data(r), std::ranges::size(r)); }
inline cbor::MutableByteView cbor_out(std::span<uint8_t> s) {
    return cbor::MutableByteView(s.data(), s.size());
}

template <typename Input>
concept adapts_in = requires(Input in) { cbor_in(std::forward<Input>(in)); };
static_assert(adapts_in<std::span<const uint8_t>>);   // a temporary view
static_assert(adapts_in<std::vector<uint8_t>&>);      // an lvalue container
static_assert(!adapts_in<std::vector<uint8_t>>);      // a temporary container: parse() would dangle

// A downstream that wants std::span fields encoded as byte strings specialises Codec itself.
template <>
struct safeheron::cbor::Codec<std::span<const std::uint8_t>> {
    static Result<void> encode(Encoder& encoder, std::span<const std::uint8_t> bytes) {
        return encoder.encode_bytes(bytes);   // a std::span is taken as a container
    }
};

struct SpanField {
    std::span<const uint8_t> payload;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&SpanField::payload)); }
};

// What the library rejects at overload resolution. std::span<uint8_t> passed to encode_to as a
// fixed buffer is rejected inside a function body instead, as std::array is
// (compile_fail_std_array_as_container).
template <typename Input>
concept parses = requires(Input in) { cbor::parse(std::forward<Input>(in)); };
static_assert(parses<std::span<const uint8_t>&>);
static_assert(!parses<std::span<const uint8_t>>);   // a temporary std::span looks like a container
// The views are secure-buffer's span, which has no container constructor and is not a contiguous
// range for std::span: a std::span and a view convert through data() and size() only.
static_assert(!std::is_constructible_v<cbor::MutableByteView, std::span<uint8_t>&&>);
static_assert(!std::is_constructible_v<cbor::MutableByteView, std::span<uint8_t>&>);
static_assert(!std::is_convertible_v<cbor::ByteView, std::span<const uint8_t>>);

// The one-line adapter USAGE recommends for the way back to std::span.
inline std::span<const uint8_t> as_std(cbor::ByteView v) { return {v.data(), v.size()}; }

static int std_span_interop() {
    const std::vector<uint8_t> frame = {0x00, 0x00, 0x00, 0x00, 0xa2, 0x01, 0x05, 0x02, 0x61, 0x71};
    std::span<const uint8_t> in = frame;                      // {1: 5, 2: "q"} after a 4-byte header
    const auto tail = in.subspan(4);
    auto whole = cbor::parse(tail);                           // a temporary span, kept first
    if (!whole || whole->type() != cbor::ItemType::map) return 20;
    auto point = cbor::decode<Point>(in.subspan(4));          // decode accepts a temporary span
    if (!point || point->x != 5 || point->label != "q") return 21;
    std::span<const uint8_t> body = in.subspan(4);
    if (!cbor::parse(body)) return 22;                        // an lvalue span
    if (!cbor::decode<Point>(body)) return 23;
    if (!cbor::parse(cbor_in(in.subspan(4)))) return 24;

    uint8_t storage[32] = {};
    std::span<uint8_t> out = storage;
    auto n1 = cbor::encode_to(*point, cbor::MutableByteView(out.data(), out.size()));
    if (!n1 || *n1 != 6) return 25;
    auto n2 = cbor::encode_to(*point, cbor_out(out.subspan(8)));    // via the adapter
    if (!n2 || storage[8] != 0xa2) return 26;

    const std::vector<uint8_t> byte_string = {0x42, 0x01, 0x02};
    auto item = cbor::parse(byte_string);
    if (!item) return 27;
    auto view = item->as_bytes_view();
    if (!view) return 28;
    std::span<const uint8_t> s(view->data(), view->size());   // through data() and size()
    if (s.size() != 2 || s[1] != 0x02) return 29;
    if (as_std(*view).data() != s.data() || as_std(*view).size() != 2) return 31;

    const uint8_t raw[] = {0xde, 0xad};
    auto encoded = cbor::encode(SpanField{raw});
    if (!encoded || *encoded != std::vector<uint8_t>{0xa1, 0x01, 0x42, 0xde, 0xad}) return 30;
    return 0;
}

// A C++20 consumer that writes a using-directive still sees ItemType and TinyCBOR's global
// enum without ambiguity (TinyCBOR comes in through the umbrella header).
namespace with_using_directive {
using namespace safeheron::cbor;
static bool names_are_unambiguous() {
    return ItemType::map != ItemType::array && SfhCborMapType != SfhCborArrayType;
}
}  // namespace with_using_directive

int main() {
    if (std::strcmp(cbor::version(), CBOR_CODEC_VERSION_STRING) != 0) return 1;
    if (!with_using_directive::names_are_unambiguous()) return 7;
    std::vector<uint8_t> in = {0x18, 0x2a};
    auto r = cbor::parse(in);
    if (!r || r->type() != cbor::ItemType::unsigned_int) return 2;

    std::vector<uint8_t> list = {0x83, 0x01, 0x02, 0x03};   // [1, 2, 3]
    auto root = cbor::parse(list);
    if (!root) return 3;
    auto arr = root->as_array();
    if (!arr) return 4;
    uint64_t sum = 0;
    for (auto item : *arr) {
        auto v = item.as_uint();
        if (!v) return 5;
        sum += *v;
    }
    if (sum != 6) return 6;
    // The views are C++20 ranges as well.
    static_assert(std::ranges::input_range<cbor::ArrayView>);
    static_assert(std::ranges::input_range<cbor::MapView>);
    const auto above_one = [](cbor::ValueView v) { return v.as_uint().value_or(0) > 1; };
    if (std::ranges::count_if(*arr, above_one) != 2) return 12;

    auto encoded = cbor::encode(std::vector<uint8_t>{0xde, 0xad});   // the encoding side, as C++20
    if (!encoded) return 8;
    auto back = cbor::parse(*encoded);
    if (!back || back->type() != cbor::ItemType::byte_string) return 9;

    auto point_bytes = cbor::encode(Point{-4, "p"});   // the typed layer, as C++20
    if (!point_bytes) return 10;
    auto point = cbor::decode<Point>(*point_bytes);
    if (!point || point->x != -4 || point->label != "p") return 11;

    // The parent's CBOR_PARSER_MAX_RECURSIONS=4 is for its own TinyCBOR (CMakeLists.txt); the
    // library keeps its limit, so ten nested arrays still parse.
    std::vector<uint8_t> nested(10, 0x81);   // [[[[[[[[[[0]]]]]]]]]]
    nested.push_back(0x00);
    if (!cbor::parse(nested)) return 13;
    return std_span_interop();
}
