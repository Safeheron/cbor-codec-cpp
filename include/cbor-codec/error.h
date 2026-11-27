// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <tl/expected.hpp>

namespace safeheron::cbor {

// Grouped by the layer that produces them (USAGE.md §3.2). invalid_utf8 is shared by parse()
// and Encoder::encode_text; out_of_memory is an allocation failure caught by the Encoder or by
// encode / encode_to / decode<T>; invalid_view is a null data() with a non-zero size in a
// ByteView, MutableByteView or std::string_view the caller passes in.
// New codes are appended, so the values of existing ones never change.
enum class ErrorCode : uint8_t {
    // parse(): entry validation
    malformed,
    truncated,
    invalid_utf8,
    trailing_data,
    nesting_too_deep,
    // view accessors
    type_mismatch,
    integer_overflow,
    unsupported_indefinite_length,
    // typed mapping
    length_mismatch,
    missing_field,
    duplicate_field,
    duplicate_key,
    invalid_value,
    unknown_field,
    // allocation failure: encoding or decode<T>
    out_of_memory,
    // encoder output
    output_error,
    buffer_too_small,
    input_overlaps_output,
    // encoder state
    encoder_misuse,
    too_few_items,
    too_many_items,
    // caller's argument: a ByteView, MutableByteView or std::string_view with a null data() and
    // a non-zero size (parse, decode<T>, encode_bytes, encode_text, a fixed-buffer Encoder /
    // encode_to); nothing is read or written
    invalid_view,
};

// Type of one CBOR data item as the views see it. Unsigned and negative integers are distinct:
// as_uint() on a negative integer is a type mismatch, not an overflow. Not called CborType: a
// program that also uses upstream TinyCBOR has a global ::CborType, and the two would be
// ambiguous after `using namespace safeheron::cbor;`.
enum class ItemType : uint8_t {
    unsigned_int,
    negative_int,
    byte_string,
    text_string,
    array,
    map,
    tag,
    boolean,
    null,
    undefined,
    simple,
    float16,
    float32,
    float64,
    integer,   // "any integer"; only ever used as Error::expected
    unknown,   // "not applicable"
};

// One step of an error path. The library's own nodes hold schema constants and positions, never
// input data: a field-table key, a field-table index, an array position, or map_value / map_key,
// which mark the value or the key of one map entry and have no value (the entry's key is input
// data; the offset locates the entry).
struct PathNode {
    enum class Kind : uint8_t { integer_key, text_field_index, array_index, map_value, map_key };
    Kind    kind  = Kind::integer_key;
    int64_t value = 0;
};

// Fixed-capacity path from the root to the offending item; never allocates. Errors bubble up
// from the leaf, so enclosing codecs prepend. When full, the innermost node is dropped so that
// the outermost kCapacity nodes survive.
struct Path {
    static constexpr std::size_t kCapacity = 8;

    std::array<PathNode, kCapacity> nodes{};
    uint8_t size = 0;

    // Returns false when a node had to be dropped.
    bool prepend(PathNode node) noexcept {
        bool kept_all = true;
        if (size == kCapacity) {
            kept_all = false;          // nodes[kCapacity - 1], the innermost, falls off
        } else {
            ++size;
        }
        for (std::size_t i = size - 1; i > 0; --i) nodes[i] = nodes[i - 1];
        nodes[0] = node;
        return kept_all;
    }
};

// Strongly typed, allocation-free error. Aggregate: Error{code, offset} is the usual spelling.
struct Error {
    ErrorCode   code           = ErrorCode::malformed;
    std::size_t offset         = 0;                   // byte offset of the offending item
    ItemType    expected       = ItemType::unknown;   // meaningful for type_mismatch
    ItemType    actual         = ItemType::unknown;
    Path        path{};
    bool        path_truncated = false;
    int         native         = 0;                   // TinyCBOR's own error code, for malformed

    // Called by each enclosing codec while the error propagates outward.
    void push_outer(PathNode node) noexcept {
        if (!path.prepend(node)) path_truncated = true;
    }
};

template <typename T>
using Result = tl::expected<T, Error>;

using tl::unexpected;

inline unexpected<Error> fail(ErrorCode code, std::size_t offset = 0) noexcept {
    return unexpected<Error>(Error{code, offset});
}

inline unexpected<Error> type_mismatch(ItemType expected, ItemType actual, std::size_t offset) noexcept {
    Error e{ErrorCode::type_mismatch, offset};
    e.expected = expected;
    e.actual   = actual;
    return unexpected<Error>(e);
}

}  // namespace safeheron::cbor
