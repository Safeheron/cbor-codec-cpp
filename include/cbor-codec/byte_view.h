// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

#include <secure-buffer/compat/span.h>

namespace safeheron::cbor {

// The library's byte views are secure-buffer's span, so that one view type crosses the company's
// libraries without conversion: aliases, not types of their own. Everything about the view itself
// (the implicit pointer-and-length constructor, operator[] and the slices with their assert-only
// preconditions, the iterator class) is secure-buffer's. The span has no container constructor;
// parse(), decode<T>() and Encoder::encode_bytes() take containers themselves (detail below).
//
// Lifetime: a view owns nothing. A view of a temporary may only be used within the same
// full-expression, as decode<T>(read()) does; a stored view, or a stored message holding one,
// needs its storage to stay alive. parse() rejects a temporary container or C array passed to it
// directly; nothing else is checked.
using ByteView = sbuf::span<const std::uint8_t>;
using MutableByteView = sbuf::span<std::uint8_t>;

namespace detail {

template <typename C>
using remove_cvref_t = std::remove_cv_t<std::remove_reference_t<C>>;

// secure-buffer's span, of any element type and length.
template <typename T>
struct is_sbuf_span : std::false_type {};
template <typename T, std::size_t Extent>
struct is_sbuf_span<sbuf::span<T, Extent>> : std::true_type {};

// data() through a const reference yields a pointer to uint8_t, and size() converts to size_t.
// Anything else (void* or a reference from data(), void from size()) is a plain "no".
template <typename C, typename = void>
struct has_readable_bytes : std::false_type {};
template <typename C>
struct has_readable_bytes<C, std::void_t<decltype(std::declval<const C&>().data()),
                                          decltype(std::declval<const C&>().size())>>
    : std::bool_constant<
          (std::is_same_v<decltype(std::declval<const C&>().data()), const std::uint8_t*> ||
           std::is_same_v<decltype(std::declval<const C&>().data()), std::uint8_t*>) &&
          std::is_convertible_v<decltype(std::declval<const C&>().size()), std::size_t>> {};

// What the container overloads of parse(), decode<T>() and Encoder::encode_bytes() take (C as
// deduced, references allowed): a contiguous uint8_t container, std::array included, since the
// span would take a temporary std::array that parse() must refuse. Not a span of any length nor a
// C array: those reach the ByteView overloads through the span's own constructors. Only the
// reference is removed: a volatile container keeps its qualifier and answers no.
template <typename C>
inline constexpr bool is_byte_container_v =
    !is_sbuf_span<remove_cvref_t<C>>::value && !std::is_array_v<std::remove_reference_t<C>> &&
    has_readable_bytes<std::remove_reference_t<C>>::value;

// The one place a container becomes a ByteView: through its const data(), so a copy-on-write
// container is not made to detach. Not noexcept: a container's data() or size() may throw.
template <typename C>
ByteView to_byte_view(const C& container) {
    return ByteView(container.data(), static_cast<std::size_t>(container.size()));
}

}  // namespace detail
}  // namespace safeheron::cbor
