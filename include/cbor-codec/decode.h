// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <new>

#include "cbor-codec/byte_view.h"
#include "cbor-codec/codec.h"
#include "cbor-codec/codec_fwd.h"
#include "cbor-codec/error.h"
#include "cbor-codec/parse.h"
#include "cbor-codec/value_view.h"

// Top-level decoding entry points (USAGE.md §3.1). The result always owns its data. Each entry
// catches std::bad_alloc from anywhere inside, a user Codec included, and reports out_of_memory;
// every other exception propagates.
namespace safeheron::cbor {

// Decodes T from an item of already-validated input, for example a field of a parsed message.
template <typename T>
[[nodiscard]] Result<T> decode(ValueView value) {
    static_assert(detail::has_codec_decode_v<T>,
                  "no Codec<T>::decode for this type: specialise cbor::Codec<T>, give the struct "
                  "a public static constexpr cbor_fields() or cbor_elements(), or include "
                  "<cbor-codec/cbor.h> for the built-in mappings (std::string_view, ByteView and "
                  "const char* are encode-only)");
    try {
        return Codec<T>::decode(value);
    } catch (const std::bad_alloc&) {
        return fail(ErrorCode::out_of_memory);
    }
}

// Validates the whole input with parse() (exactly one item, nothing after it), then decodes T.
template <typename T>
[[nodiscard]] Result<T> decode(ByteView input) {
    auto root = parse(input);
    if (!root) return unexpected(root.error());
    return decode<T>(*root);
}

// The same from a contiguous uint8_t container, a temporary one included: the result owns its
// data, so nothing outlives the call.
template <typename T, typename C, std::enable_if_t<detail::is_byte_container_v<C>, int> = 0>
[[nodiscard]] Result<T> decode(const C& input) {
    return decode<T>(detail::to_byte_view(input));
}

}  // namespace safeheron::cbor
