// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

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
// input data: a field-table key or index, an array position, or the position of a map entry
// whose value or key is at fault (the entry's key is input data and is never recorded).
struct PathNode {
    enum class Kind : uint8_t { integer_key, text_key, array_index, map_value, map_key };
    Kind kind = Kind::integer_key;
    // integer_key: the key; text_key: the field's position in its field table; array_index: the
    // index; map_value / map_key: the entry's position in the map. All counted from 0.
    int64_t value = 0;
    // text_key from struct decoding: the key as the type declares it; data() is never null (an
    // empty key is ""). text_key added by a custom Codec: no name, data() is null. Other kinds:
    // empty. The explicit initializer lets {kind, value} compile without
    // -Wmissing-field-initializers.
    std::string_view name = {};
};

struct Error;

namespace detail {

// One entry of a text-keyed type's static key table: the key and its position in the field
// table. An error path refers to the entry, so it must outlive every Error that names it.
struct TextKey {
    std::string_view name;
    std::size_t      index;
};

// The only way to add a text_key node that carries its name; used by struct decoding.
inline void push_outer_text_key(Error& error, const TextKey& key) noexcept;

}  // namespace detail

// Fixed-capacity path from the root to the offending item; never allocates. Errors bubble up
// from the leaf, so enclosing codecs prepend. Once full, the innermost kCapacity / 2 nodes stay as
// first recorded and the outermost kCapacity / 2 are kept up to date; the nodes in between are
// counted in depth() only.
class Path {
public:
    static constexpr std::size_t kCapacity = 16;

    std::size_t size() const noexcept { return size_; }     // nodes recorded, at most kCapacity
    std::size_t depth() const noexcept { return depth_; }   // nodes in the full path
    bool truncated() const noexcept { return depth() > size(); }

    // i < size(); outermost first.
    PathNode operator[](std::size_t i) const noexcept {
        if (i >= size_) return PathNode{};
        if (kinds_[i] == kTextKeyRef) {
            const detail::TextKey& key = *text_key_at(i);
            return PathNode{PathNode::Kind::text_key, static_cast<int64_t>(key.index), key.name};
        }
        return PathNode{static_cast<PathNode::Kind>(kinds_[i]), values_[i]};
    }

    // Adds the node of an enclosing level. A text_key node keeps its index only: `name` is any
    // string_view, which the path has no room for.
    void prepend(PathNode node) noexcept {
        auto code = static_cast<std::uint8_t>(node.kind);
        // The internal code is never taken from a caller's node, whatever its kind claims.
        if (code == kTextKeyRef) code = static_cast<std::uint8_t>(PathNode::Kind::text_key);
        put(code, node.value);
    }

private:
    friend void detail::push_outer_text_key(Error& error, const detail::TextKey& key) noexcept;

    // Kind code of a text_key node whose value is the address of a detail::TextKey. It stays in
    // the private storage: operator[] turns it back into the index and the name.
    static constexpr std::uint8_t kTextKeyRef = 0xff;
    static_assert(sizeof(std::uintptr_t) <= sizeof(int64_t), "a key reference fits a node value");

    void prepend_text_key(const detail::TextKey& key) noexcept {
        // uintptr_t holds any object pointer and fits in 64 bits (zero-extended on 32-bit
        // targets). uint64_t to int64_t is modular (C++20; implementation-defined before, and
        // modular on GCC, Clang and MSVC), so text_key_at() gets the same address back.
        const auto address = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&key));
        put(kTextKeyRef, static_cast<int64_t>(address));
    }

    const detail::TextKey* text_key_at(std::size_t i) const noexcept {
        const auto address = static_cast<std::uint64_t>(values_[i]);
        return reinterpret_cast<const detail::TextKey*>(static_cast<std::uintptr_t>(address));
    }

    void put(std::uint8_t kind, int64_t value) noexcept {
        // Full: the innermost half stays as first recorded; the node dropped is the innermost of
        // the outer half, so the outer half always holds the outermost nodes.
        std::size_t shifted = kCapacity / 2 - 1;   // nodes [0, shifted) move right by one
        if (size_ < kCapacity) shifted = size_++;
        for (std::size_t i = shifted; i > 0; --i) {
            values_[i] = values_[i - 1];
            kinds_[i]  = kinds_[i - 1];
        }
        values_[0] = value;
        kinds_[0]  = kind;
        // (max)(): <windows.h> without NOMINMAX defines a max macro.
        if (depth_ != (std::numeric_limits<std::uint16_t>::max)()) ++depth_;
    }

    std::array<int64_t, kCapacity>      values_{};
    std::array<std::uint8_t, kCapacity> kinds_{};
    std::uint8_t                        size_  = 0;
    std::uint16_t                       depth_ = 0;   // stops at its maximum rather than wrapping
};

// Strongly typed, allocation-free error. Aggregate: Error{code, offset} is the usual spelling.
struct Error {
    ErrorCode   code     = ErrorCode::malformed;
    std::size_t offset   = 0;                   // byte offset of the offending item
    ItemType    expected = ItemType::unknown;   // meaningful for type_mismatch
    ItemType    actual   = ItemType::unknown;
    Path        path{};                         // path.truncated() when deeper than recorded
    int         native   = 0;                   // TinyCBOR's own error code, for malformed

    // Called by each enclosing codec while the error propagates outward.
    void push_outer(PathNode node) noexcept { path.prepend(node); }
};

namespace detail {

inline void push_outer_text_key(Error& error, const TextKey& key) noexcept {
    error.path.prepend_text_key(key);
}

}  // namespace detail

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
