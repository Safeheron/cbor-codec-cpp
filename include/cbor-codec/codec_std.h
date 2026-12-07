// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "cbor-codec/codec.h"
#include "cbor-codec/codec_fwd.h"
#include "cbor-codec/encoder.h"
#include "cbor-codec/error.h"
#include "cbor-codec/value_view.h"

// Built-in Codecs for standard containers (USAGE.md §5.1): std::vector<T> and std::array<T, N> of
// non-byte elements and std::tuple map to arrays, std::map to maps, std::optional<T> to T. Each
// one exists only when its element types have a Codec, and encodes (decodes) only when they all
// do. Byte containers are byte strings, see codec.h. An error from an element gains the
// element's path node on its way out.
namespace safeheron::cbor {

namespace detail {

template <typename T>
inline constexpr bool is_byte_v = std::is_same_v<T, std::uint8_t> || std::is_same_v<T, std::byte>;

// The most element storage, in bytes, that decoding a std::vector<T> reserves before its items
// decode.
inline constexpr std::size_t kMaxReserveBytes = 64 * 1024;

inline unexpected<Error> at_index(Error error, std::size_t index) noexcept {
    error.push_outer(PathNode{PathNode::Kind::array_index, static_cast<std::int64_t>(index)});
    return unexpected<Error>(error);
}

// The path node of an error in the value or in the key of a map's entry number `entry` (counted
// from 0), whatever the key type. Neither records the key: it is input data, which an Error
// never holds.
inline unexpected<Error> at_map_value(Error error, std::size_t entry) noexcept {
    error.push_outer(PathNode{PathNode::Kind::map_value, static_cast<std::int64_t>(entry)});
    return unexpected<Error>(error);
}

inline unexpected<Error> at_map_key(Error error, std::size_t entry) noexcept {
    error.push_outer(PathNode{PathNode::Kind::map_key, static_cast<std::int64_t>(entry)});
    return unexpected<Error>(error);
}

}  // namespace detail

// The composites below declare encode() and decode() only in the directions their element types
// support, so that has_codec_encode_v / has_codec_decode_v report them truthfully: a
// std::vector<std::string_view> encodes but does not decode. Each condition depends on the member
// template's own parameter (U = T, or B), which makes it a constraint rather than a hard error.

// std::vector<T> of non-byte elements, any allocator: an array, element by element.
template <typename T, typename Alloc>
struct Codec<std::vector<T, Alloc>,
             std::enable_if_t<!detail::is_byte_v<T> && detail::has_codec_v<T>>> {
    template <typename U = T, std::enable_if_t<detail::has_codec_encode_v<U>, int> = 0>
    static Result<void> encode(Encoder& encoder, const std::vector<T, Alloc>& value) {
        auto array = encoder.start_array(value.size());
        if (!array) return unexpected(array.error());
        // const T&, not const auto&: std::vector<bool> hands out a proxy, which libc++ (macOS)
        // does not make a bool; binding it to const bool& converts it.
        for (const T& element : value) {
            if (auto r = array->add(element); !r) return r;
        }
        return array->end();
    }

    // Reserves the declared length, up to kMaxReserveBytes of element storage; a longer array
    // grows from there as its items decode. parse() bounds the item count by the input size, not
    // the memory: every item takes at least one byte of input but sizeof(T) bytes in the vector,
    // so reserving the whole declared length would let a short input whose items do not decode
    // allocate up to sizeof(T) times its size before the first item fails.
    template <typename U = T, std::enable_if_t<detail::has_codec_decode_v<U>, int> = 0>
    static Result<std::vector<T, Alloc>> decode(ValueView value) {
        auto array = value.as_array();
        if (!array) return unexpected(array.error());
        std::vector<T, Alloc> out;
        out.reserve((std::min)(array->size(), detail::kMaxReserveBytes / sizeof(T)));
        std::size_t index = 0;
        for (auto item : *array) {
            auto element = Codec<T>::decode(item);
            if (!element) return detail::at_index(element.error(), index);
            out.push_back(std::move(*element));
            ++index;
        }
        return out;
    }
};

// std::array<T, N> of non-byte elements: an array of exactly N elements (length_mismatch
// otherwise). Decoding needs T to be default-constructible.
template <typename T, std::size_t N>
struct Codec<std::array<T, N>, std::enable_if_t<!detail::is_byte_v<T> && detail::has_codec_v<T>>> {
    template <typename U = T, std::enable_if_t<detail::has_codec_encode_v<U>, int> = 0>
    static Result<void> encode(Encoder& encoder, const std::array<T, N>& value) {
        auto array = encoder.start_array(N);
        if (!array) return unexpected(array.error());
        for (const auto& element : value) {
            if (auto r = array->add(element); !r) return r;
        }
        return array->end();
    }

    template <typename U = T, std::enable_if_t<detail::has_codec_decode_v<U>, int> = 0>
    static Result<std::array<T, N>> decode(ValueView value) {
        static_assert(std::is_default_constructible_v<T>,
                      "decoding a std::array<T, N> default-constructs its elements, then assigns "
                      "them: T must be default-constructible");
        auto array = value.as_array();
        if (!array) return unexpected(array.error());
        if (array->size() != N) return fail(ErrorCode::length_mismatch, value.offset());
        std::array<T, N> out{};
        std::size_t index = 0;
        for (auto item : *array) {
            auto element = Codec<T>::decode(item);
            if (!element) return detail::at_index(element.error(), index);
            out[index] = std::move(*element);
            ++index;
        }
        return out;
    }
};

// std::tuple<Ts...>: an array by position, exactly sizeof...(Ts) elements. Decoding needs every
// element type to be default-constructible.
template <typename... Ts>
struct Codec<std::tuple<Ts...>, std::enable_if_t<(detail::has_codec_v<Ts> && ...)>> {
    template <bool B = (detail::has_codec_encode_v<Ts> && ...), std::enable_if_t<B, int> = 0>
    static Result<void> encode(Encoder& encoder, const std::tuple<Ts...>& value) {
        auto array = encoder.start_array(sizeof...(Ts));
        if (!array) return unexpected(array.error());
        if (auto r = encode_elements(*array, value, std::index_sequence_for<Ts...>{}); !r) return r;
        return array->end();
    }

    template <bool B = (detail::has_codec_decode_v<Ts> && ...), std::enable_if_t<B, int> = 0>
    static Result<std::tuple<Ts...>> decode(ValueView value) {
        static_assert((std::is_default_constructible_v<Ts> && ...),
                      "decoding a std::tuple default-constructs its elements, then assigns them: "
                      "every element type must be default-constructible");
        auto array = value.as_array();
        if (!array) return unexpected(array.error());
        if (array->size() != sizeof...(Ts)) return fail(ErrorCode::length_mismatch, value.offset());
        std::tuple<Ts...> out{};
        auto it = array->begin();
        if (auto r = decode_elements(it, out, std::index_sequence_for<Ts...>{}); !r) {
            return unexpected(r.error());
        }
        return out;
    }

private:
    template <std::size_t... I>
    static Result<void> encode_elements(ArrayEncoder& array, const std::tuple<Ts...>& value,
                                        std::index_sequence<I...>) {
        Result<void> r;
        (void)((r = array.add(std::get<I>(value)), static_cast<bool>(r)) && ...);
        return r;
    }

    template <std::size_t... I>
    static Result<void> decode_elements(ArrayView::iterator& it, std::tuple<Ts...>& out,
                                        std::index_sequence<I...>) {
        Result<void> r;
        (void)((r = decode_element<I>(it, out), static_cast<bool>(r)) && ...);
        return r;
    }

    template <std::size_t I>
    static Result<void> decode_element(ArrayView::iterator& it, std::tuple<Ts...>& out) {
        using E = std::tuple_element_t<I, std::tuple<Ts...>>;
        auto element = Codec<E>::decode(*it);
        ++it;
        if (!element) return detail::at_index(element.error(), I);
        std::get<I>(out) = std::move(*element);
        return {};
    }
};

// std::map<K, V>: a map written in K's order. Decoding rejects a key seen twice with
// duplicate_key (no first-wins or last-wins), at that key's offset. An error in an entry's key,
// duplicate_key included, gains a map_key node; an error in its value, a map_value node; both
// hold the entry's position in the input map.
template <typename K, typename V, typename Compare, typename Alloc>
struct Codec<std::map<K, V, Compare, Alloc>,
             std::enable_if_t<detail::has_codec_v<K> && detail::has_codec_v<V>>> {
    template <bool B = detail::has_codec_encode_v<K> && detail::has_codec_encode_v<V>,
              std::enable_if_t<B, int> = 0>
    static Result<void> encode(Encoder& encoder, const std::map<K, V, Compare, Alloc>& value) {
        auto map = encoder.start_map(value.size());
        if (!map) return unexpected(map.error());
        for (const auto& [key, mapped] : value) {
            if (auto r = map->entry(key, mapped); !r) return r;
        }
        return map->end();
    }

    template <bool B = detail::has_codec_decode_v<K> && detail::has_codec_decode_v<V>,
              std::enable_if_t<B, int> = 0>
    static Result<std::map<K, V, Compare, Alloc>> decode(ValueView value) {
        auto map = value.as_map();
        if (!map) return unexpected(map.error());
        std::map<K, V, Compare, Alloc> out;
        std::size_t position = 0;   // the entry's position in the input
        for (auto entry : *map) {
            auto key = Codec<K>::decode(entry.key);
            if (!key) return detail::at_map_key(key.error(), position);
            // Where the key goes; a key there that the comparator finds equivalent is a duplicate.
            const auto at = out.lower_bound(*key);
            if (at != out.end() && !out.key_comp()(*key, at->first)) {
                return detail::at_map_key(Error{ErrorCode::duplicate_key, entry.key.offset()},
                                          position);
            }
            auto mapped = Codec<V>::decode(entry.value);
            if (!mapped) return detail::at_map_value(mapped.error(), position);
            out.emplace_hint(at, std::move(*key), std::move(*mapped));
            ++position;
        }
        return out;
    }
};

// std::optional<T> outside a field: a present value is T; an empty one cannot be written
// (invalid_value), because only fields can be absent. Decoding wraps T; null is T's type
// mismatch. Fields and elements with cbor::nullable are handled by struct_mapping.h.
template <typename T>
struct Codec<std::optional<T>, std::enable_if_t<detail::has_codec_v<T>>> {
    template <typename U = T, std::enable_if_t<detail::has_codec_encode_v<U>, int> = 0>
    static Result<void> encode(Encoder& encoder, const std::optional<T>& value) {
        if (!value) return fail(ErrorCode::invalid_value);
        return encoder.encode(*value);
    }

    template <typename U = T, std::enable_if_t<detail::has_codec_decode_v<U>, int> = 0>
    static Result<std::optional<T>> decode(ValueView value) {
        auto inner = Codec<T>::decode(value);
        if (!inner) return unexpected(inner.error());
        return std::optional<T>(std::move(*inner));
    }
};

}  // namespace safeheron::cbor
