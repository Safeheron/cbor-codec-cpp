// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <type_traits>
#include <utility>

namespace safeheron::cbor {

class Encoder;
class ValueView;

// The one type-mapping extension point (USAGE.md §5.3). Specialise it for your type:
//
//     template <> struct cbor::Codec<MyType> {
//         static Result<void>   encode(Encoder& encoder, const MyType& value);   // exactly one item
//         static Result<MyType> decode(ValueView value);
//     };
//
// Either member may be left out: a type without encode() can only be decoded, and vice versa.
//
// The second parameter only serves the library's own partial specialisations of type families
// (every integer type, every allocator); a user specialisation leaves it at its default.
template <typename T, typename Enable = void>
struct Codec;

namespace detail {

template <typename T, typename = void>
struct has_codec_encode : std::false_type {};
template <typename T>
struct has_codec_encode<T, std::void_t<decltype(Codec<T>::encode(std::declval<Encoder&>(),
                                                                 std::declval<const T&>()))>>
    : std::true_type {};

template <typename T>
inline constexpr bool has_codec_encode_v = has_codec_encode<T>::value;

template <typename T, typename = void>
struct has_codec_decode : std::false_type {};
template <typename T>
struct has_codec_decode<T, std::void_t<decltype(Codec<T>::decode(std::declval<ValueView>()))>>
    : std::true_type {};

template <typename T>
inline constexpr bool has_codec_decode_v = has_codec_decode<T>::value;

// A type the library can map in at least one direction.
template <typename T>
inline constexpr bool has_codec_v = has_codec_encode_v<T> || has_codec_decode_v<T>;

}  // namespace detail
}  // namespace safeheron::cbor
