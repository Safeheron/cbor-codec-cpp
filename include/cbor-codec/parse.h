// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <type_traits>

#include "cbor-codec/byte_view.h"
#include "cbor-codec/value_view.h"

namespace safeheron::cbor {

// Validate the whole input once (well-formed, including indefinite-length items, which pass here
// and are reported by the view accessors that would read them; valid UTF-8; no trailing bytes;
// nesting within the engine limit); on success return a view at the root item. The input buffer
// must stay alive and unmodified for as long as any derived view is used. Modifying it between
// calls is a contract violation with an undefined result, but never an out-of-bounds read: when
// the change is detected, debug builds assert and release builds fail closed (iteration ends,
// accessors return `malformed`, size() returns 0); a change that leaves the descriptors and
// structure intact just yields the new values. Modifying it while a call runs (another thread,
// or an untrusted host in a TEE) is a data race with no guarantee at all.
//
// Stack: validation (and, on failure, locating the error) recurses once per nesting level, up to
// the build's limit (CMake option CBOR_CODEC_MAX_NESTING, default 256 levels), which an input of
// a few hundred bytes reaches. At the default limit parse() needs about 64 KB of stack (measured
// with GCC 13 on Linux: about 60 KB optimized, 68 KB unoptimized), growing linearly with the
// limit. Decoding a recursive type (a recursive struct mapping or Codec) recurses with the
// input as well, needing several times more: about 0.3-0.4 MB at the default limit with GCC.
//
// A view with a null data() and a non-zero size breaks the span's precondition; parse() reports
// it as invalid_view at offset 0 and reads nothing.
Result<ValueView> parse(ByteView input) noexcept;

// A contiguous uint8_t container (std::vector, SecureBytes, std::array, a C++20 std::span), an
// lvalue: parsed in place. Not noexcept: the container's data() or size() may throw.
template <typename C, std::enable_if_t<detail::is_byte_container_v<C>, int> = 0>
Result<ValueView> parse(const C& container) {
    return parse(detail::to_byte_view(container));
}

// Rvalue containers and C arrays are rejected: the returned view would dangle at once. Spans of
// any length are views and fine as rvalues (parse(ByteView(p, n)), parse(as_span(seed))). A
// temporary of any other view type (a std::span) looks like a container here: keep it in a
// variable, or wrap it, as ByteView(s.data(), s.size()). Never build a view of a temporary
// container or array, as parse({{0x18, 0x2a}}) does implicitly: that compiles, and the result
// dangles at once.
template <typename C,
          std::enable_if_t<!std::is_lvalue_reference_v<C> &&
                               (detail::is_byte_container_v<C> ||
                                std::is_array_v<std::remove_reference_t<C>>),
                           int> = 0>
Result<ValueView> parse(C&&) = delete;

}  // namespace safeheron::cbor
