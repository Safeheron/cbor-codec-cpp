// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <new>
#include <type_traits>
#include <utility>

#include <cbor-codec/tinycbor/cbor.h>

#include "cbor-codec/byte_view.h"
#include "cbor-codec/error.h"

namespace safeheron::cbor::detail {

// Output-container detection (USAGE.md §4.5). Path (1): append(const uint8_t*, size_t); the
// signature itself fixes the byte meaning, value_type is not consulted. Path (2):
// insert(end, first, last) with value_type exactly uint8_t or std::byte. Both: append wins.
template <typename C, typename = void>
struct has_byte_append : std::false_type {};
template <typename C>
struct has_byte_append<C, std::void_t<decltype(std::declval<C&>().append(
                              std::declval<const std::uint8_t*>(), std::declval<std::size_t>()))>>
    : std::true_type {};

template <typename C, typename = void>
struct has_byte_insert : std::false_type {};
template <typename C>
struct has_byte_insert<C, std::void_t<typename C::value_type,
                                      decltype(std::declval<C&>().insert(
                                          std::declval<C&>().end(),
                                          std::declval<const typename C::value_type*>(),
                                          std::declval<const typename C::value_type*>()))>>
    : std::bool_constant<std::is_same_v<typename C::value_type, std::uint8_t> ||
                         std::is_same_v<typename C::value_type, std::byte>> {};

template <typename C>
inline constexpr bool has_byte_append_v = has_byte_append<C>::value;
template <typename C>
inline constexpr bool has_byte_insert_v = has_byte_insert<C>::value;
template <typename C>
inline constexpr bool is_output_container_v = has_byte_append_v<C> || has_byte_insert_v<C>;

// A writable span of any length, cv-qualified or not: MutableByteView, or a fixed-length one such
// as as_writable_span(SecureArray) gives. What the fixed-buffer overloads take, and all they take.
// Being templates constrained on this, they never ask whether some other argument converts to a
// MutableByteView, so whatever members a container has never affect overload resolution.
template <typename B>
struct is_writable_span : std::false_type {};
template <std::size_t Extent>
struct is_writable_span<sbuf::span<std::uint8_t, Extent>> : std::true_type {};
template <typename B>
inline constexpr bool is_writable_span_v = is_writable_span<std::remove_cv_t<B>>::value;

// A pointer to bytes: uint8_t / unsigned char, char, signed char or std::byte, any cv. False,
// never ill-formed, for anything else (void*, a pointer to an incomplete type, a class).
template <typename P>
struct is_byte_pointer : std::false_type {};
template <typename E>
struct is_byte_pointer<E*>
    : std::bool_constant<std::is_same_v<std::remove_cv_t<E>, unsigned char> ||
                         std::is_same_v<std::remove_cv_t<E>, char> ||
                         std::is_same_v<std::remove_cv_t<E>, signed char> ||
                         std::is_same_v<std::remove_cv_t<E>, std::byte>> {};

// A container whose current content can be located through const data() and size(), so that
// input lying inside it can be detected (PITFALLS.md §3.1). Any other container is simply not
// checked; const access only, since a non-const data() may have side effects (copy-on-write).
template <typename C, typename = void>
struct has_byte_storage : std::false_type {};
template <typename C>
struct has_byte_storage<C, std::void_t<decltype(std::declval<const C&>().data()),
                                       decltype(std::declval<const C&>().size())>>
    : std::bool_constant<
          is_byte_pointer<decltype(std::declval<const C&>().data())>::value &&
          std::is_convertible_v<decltype(std::declval<const C&>().size()), std::size_t>> {};

template <typename C>
inline constexpr bool has_byte_storage_v = has_byte_storage<C>::value;

// Whether [a, a + a_len) and [b, b + b_len) share a byte. std::less orders pointers into
// unrelated objects too, where the built-in < does not.
inline bool ranges_overlap(const void* a, std::size_t a_len, const void* b,
                           std::size_t b_len) noexcept {
    if (a_len == 0 || b_len == 0) return false;
    const auto* x = static_cast<const std::uint8_t*>(a);
    const auto* y = static_cast<const std::uint8_t*>(b);
    const std::less<const std::uint8_t*> before;
    return before(x, y + b_len) && before(y, x + a_len);
}

// Whether [data, data + len) lies in the current content of container C at `out`. Only a
// backstop: a data() or size() that throws counts as no overlap.
template <typename C>
bool content_overlaps(void* out, const void* data, std::size_t len) noexcept {
    const auto& c = *static_cast<const C*>(out);
    try {
        return ranges_overlap(c.data(), static_cast<std::size_t>(c.size()), data, len);
    } catch (...) {
        return false;
    }
}

// State shared between an Encoder and the writer callback TinyCBOR calls for every chunk it
// produces. Lives inside the Encoder, which is neither copyable nor movable, so the pointer
// TinyCBOR keeps to it stays valid.
struct Sink {
    void*       out     = nullptr;                    // the caller's container
    std::size_t written = 0;                          // bytes appended by this Encoder
    ErrorCode   error   = ErrorCode::output_error;    // meaningful once `failed` is set
    bool        failed  = false;                      // the container threw
    // content_overlaps<C>, or null when C does not expose its content (has_byte_storage_v)
    bool (*overlaps)(void* out, const void* data, std::size_t len) noexcept = nullptr;
};

// TinyCBOR writer callback for container C: appends one chunk through C's byte interface. No
// exception crosses TinyCBOR's C frames: std::bad_alloc becomes out_of_memory, anything else
// output_error, recorded in the sink for the Encoder to report. After a failure the container is
// not called again: TinyCBOR still hands over a string's payload after an out-of-memory on its
// length head, and the first error must stay.
template <typename C>
SfhCborError write_chunk(void* token, const void* data, std::size_t len,
                         SfhCborEncoderAppendType) noexcept {
    auto& sink = *static_cast<Sink*>(token);
    if (sink.failed) {
        return sink.error == ErrorCode::out_of_memory ? SfhCborErrorOutOfMemory : SfhCborErrorIO;
    }
    auto& out = *static_cast<C*>(sink.out);
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    try {
        if constexpr (has_byte_append_v<C>) {
            out.append(bytes, len);
        } else {
            using V = typename C::value_type;
            const V* first = reinterpret_cast<const V*>(bytes);
            out.insert(out.end(), first, first + len);
        }
    } catch (const std::bad_alloc&) {
        sink.failed = true;
        sink.error = ErrorCode::out_of_memory;
        return SfhCborErrorOutOfMemory;
    } catch (...) {
        sink.failed = true;
        sink.error = ErrorCode::output_error;
        return SfhCborErrorIO;
    }
    sink.written += len;
    return SfhCborNoError;
}

}  // namespace safeheron::cbor::detail
