// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "cbor-codec/byte_view.h"
#include "cbor-codec/codec_fwd.h"
#include "cbor-codec/encoder.h"
#include "cbor-codec/error.h"
#include "cbor-codec/value_view.h"

// Built-in Codecs for leaf types (USAGE.md §5.1). Encode-only: std::string_view, const char*,
// char arrays, ByteView. Containers of non-byte elements, tuples, std::map and std::optional are
// in codec_std.h; struct mapping in struct_mapping.h.
namespace safeheron::cbor {

namespace detail {

// Character types are text units, not numbers: no integer mapping for them, and no mapping for
// containers of them either (std::string excepted, which is text).
template <typename T>
struct is_char_type : std::bool_constant<std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
                                         std::is_same_v<T, char16_t> ||
                                         std::is_same_v<T, char32_t>> {};
#if defined(__cpp_char8_t)
template <>
struct is_char_type<char8_t> : std::true_type {};
#endif

// Integers wider than 64 bits (such as __int128 in GNU mode, where is_integral is true for it)
// have no built-in mapping: CBOR's integer major types carry at most 64 bits.
template <typename T>
inline constexpr bool is_cbor_integer_v = std::is_integral_v<T> && !std::is_same_v<T, bool> &&
                                          !is_char_type<T>::value && sizeof(T) <= 8;

// Length of a char array up to its first NUL, never past its end.
template <std::size_t N>
constexpr std::size_t bounded_length(const char (&text)[N]) noexcept {
    std::size_t n = 0;
    while (n < N && text[n] != '\0') ++n;
    return n;
}

}  // namespace detail

template <>
struct Codec<bool> {
    static Result<void> encode(Encoder& encoder, bool value) { return encoder.encode_bool(value); }
    static Result<bool> decode(ValueView value) { return value.as_bool(); }
};

// Every integer type: non-negative values as unsigned, negative as negative; shortest width.
template <typename T>
struct Codec<T, std::enable_if_t<detail::is_cbor_integer_v<T>>> {
    static Result<void> encode(Encoder& encoder, T value) {
        if constexpr (std::is_signed_v<T>) {
            return encoder.encode_int(static_cast<std::int64_t>(value));
        } else {
            return encoder.encode_uint(static_cast<std::uint64_t>(value));
        }
    }

    // Unsigned targets take only unsigned integers (a negative one is a type mismatch); signed
    // targets take both. A value outside T's range is integer_overflow, never truncated.
    // (min)() and (max)(): <windows.h> without NOMINMAX defines min and max macros.
    static Result<T> decode(ValueView value) {
        if constexpr (std::is_signed_v<T>) {
            auto n = value.as_int();
            if (!n) return unexpected(n.error());
            if (*n < static_cast<std::int64_t>((std::numeric_limits<T>::min)()) ||
                *n > static_cast<std::int64_t>((std::numeric_limits<T>::max)())) {
                return fail(ErrorCode::integer_overflow, value.offset());
            }
            return static_cast<T>(*n);
        } else {
            auto n = value.as_uint();
            if (!n) return unexpected(n.error());
            if (*n > static_cast<std::uint64_t>((std::numeric_limits<T>::max)())) {
                return fail(ErrorCode::integer_overflow, value.offset());
            }
            return static_cast<T>(*n);
        }
    }
};

template <>
struct Codec<std::string_view> {
    static Result<void> encode(Encoder& encoder, std::string_view value) {
        return encoder.encode_text(value);
    }
};

template <typename Traits, typename Alloc>
struct Codec<std::basic_string<char, Traits, Alloc>> {
    static Result<void> encode(Encoder&                                        encoder,
                               const std::basic_string<char, Traits, Alloc>& value) {
        return encoder.encode_text(std::string_view(value.data(), value.size()));
    }
    static Result<std::basic_string<char, Traits, Alloc>> decode(ValueView value) {
        auto text = value.as_text_view();
        if (!text) return unexpected(text.error());
        return std::basic_string<char, Traits, Alloc>(text->data(), text->size());
    }
};

// A null pointer is not a string: invalid_value, nothing written.
template <>
struct Codec<const char*> {
    static Result<void> encode(Encoder& encoder, const char* value) {
        if (value == nullptr) return fail(ErrorCode::invalid_value);
        return encoder.encode_text(std::string_view(value));
    }
};

// String literals and other char arrays: the text up to the first NUL, never past the array.
template <std::size_t N>
struct Codec<char[N]> {
    static Result<void> encode(Encoder& encoder, const char (&value)[N]) {
        return encoder.encode_text(std::string_view(value, detail::bounded_length(value)));
    }
};

template <typename Alloc>
struct Codec<std::vector<std::uint8_t, Alloc>> {
    static Result<void> encode(Encoder& encoder, const std::vector<std::uint8_t, Alloc>& value) {
        return encoder.encode_bytes(ByteView(value.data(), value.size()));
    }
    static Result<std::vector<std::uint8_t, Alloc>> decode(ValueView value) {
        auto bytes = value.as_bytes_view();
        if (!bytes) return unexpected(bytes.error());
        return std::vector<std::uint8_t, Alloc>(bytes->data(), bytes->data() + bytes->size());
    }
};

template <typename Alloc>
struct Codec<std::vector<std::byte, Alloc>> {
    static Result<void> encode(Encoder& encoder, const std::vector<std::byte, Alloc>& value) {
        return encoder.encode_bytes(
            ByteView(reinterpret_cast<const std::uint8_t*>(value.data()), value.size()));
    }
    static Result<std::vector<std::byte, Alloc>> decode(ValueView value) {
        auto bytes = value.as_bytes_view();
        if (!bytes) return unexpected(bytes.error());
        const auto* first = reinterpret_cast<const std::byte*>(bytes->data());
        return std::vector<std::byte, Alloc>(first, first + bytes->size());
    }
};

template <std::size_t N>
struct Codec<std::array<std::uint8_t, N>> {
    static Result<void> encode(Encoder& encoder, const std::array<std::uint8_t, N>& value) {
        return encoder.encode_bytes(ByteView(value.data(), N));
    }
    // The byte string must hold exactly N bytes: length_mismatch otherwise.
    static Result<std::array<std::uint8_t, N>> decode(ValueView value) {
        auto bytes = value.as_bytes_view();
        if (!bytes) return unexpected(bytes.error());
        if (bytes->size() != N) return fail(ErrorCode::length_mismatch, value.offset());
        std::array<std::uint8_t, N> out{};
        std::copy(bytes->data(), bytes->data() + N, out.begin());
        return out;
    }
};

template <std::size_t N>
struct Codec<std::array<std::byte, N>> {
    static Result<void> encode(Encoder& encoder, const std::array<std::byte, N>& value) {
        return encoder.encode_bytes(
            ByteView(reinterpret_cast<const std::uint8_t*>(value.data()), N));
    }
    static Result<std::array<std::byte, N>> decode(ValueView value) {
        auto bytes = value.as_bytes_view();
        if (!bytes) return unexpected(bytes.error());
        if (bytes->size() != N) return fail(ErrorCode::length_mismatch, value.offset());
        std::array<std::byte, N> out{};
        const auto* first = reinterpret_cast<const std::byte*>(bytes->data());
        std::copy(first, first + N, out.begin());
        return out;
    }
};

template <>
struct Codec<ByteView> {
    static Result<void> encode(Encoder& encoder, ByteView value) {
        return encoder.encode_bytes(value);
    }
};

}  // namespace safeheron::cbor
