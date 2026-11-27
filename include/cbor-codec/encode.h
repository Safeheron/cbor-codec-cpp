// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include <vector>

#include "cbor-codec/byte_view.h"
#include "cbor-codec/codec.h"
#include "cbor-codec/encoder.h"
#include "cbor-codec/error.h"

// Top-level encoding entry points (USAGE.md §4.1-§4.2). Each one catches std::bad_alloc from
// anywhere inside, a user Codec included, and reports out_of_memory; every other exception
// propagates.
namespace safeheron::cbor {

// Appends the encoding of `value` after `out`'s existing content and returns the bytes appended,
// not out's size. A failure leaves partial output behind that is not valid CBOR. `value` must not
// refer to any of `out`'s memory, however the reference was obtained; doing so is undefined
// behavior (PITFALLS.md §3.1). Detection is a best-effort backstop: a field viewing bytes already
// in `out` usually goes unnoticed, since the array or map head written before it may have moved
// `out`.
template <typename T, typename Out,
          std::enable_if_t<!detail::is_writable_span_v<Out>, int> = 0>
[[nodiscard]] Result<std::size_t> encode_to(const T& value, Out& out) {
    try {
        Encoder encoder(out);
        if (auto r = encoder.encode(value); !r) return unexpected(r.error());
        return encoder.finish();
    } catch (const std::bad_alloc&) {
        return fail(ErrorCode::out_of_memory);
    }
}

// Writes into a fixed buffer, a writable span of any length (a MutableByteView), from its start;
// not enough room is buffer_too_small. `value` must not refer to any of `buffer`'s memory
// (undefined behavior); a byte or text string inside it is currently reported as
// input_overlaps_output.
template <typename T, typename Buffer,
          std::enable_if_t<detail::is_writable_span_v<Buffer>, int> = 0>
[[nodiscard]] Result<std::size_t> encode_to(const T& value, Buffer buffer) {
    try {
        Encoder encoder(buffer);
        if (auto r = encoder.encode(value); !r) return unexpected(r.error());
        return encoder.finish();
    } catch (const std::bad_alloc&) {
        return fail(ErrorCode::out_of_memory);
    }
}

// Encodes into a fresh, default-constructed Out and moves it out; no copy of the output bytes.
template <typename Out = std::vector<std::uint8_t>, typename T>
[[nodiscard]] Result<Out> encode(const T& value) {
    try {
        Out out;
        if (auto n = encode_to(value, out); !n) return unexpected(n.error());
        return out;
    } catch (const std::bad_alloc&) {
        return fail(ErrorCode::out_of_memory);
    }
}

}  // namespace safeheron::cbor
