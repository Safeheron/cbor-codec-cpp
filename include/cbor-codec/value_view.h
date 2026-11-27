// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>

#include "cbor-codec/byte_view.h"
#include "cbor-codec/detail/cursor.h"
#include "cbor-codec/error.h"

namespace safeheron::cbor {

class ValueView;
class ArrayView;
class MapView;

namespace detail {
struct Access;
}  // namespace detail

// A non-owning cursor at one CBOR item of validated input. Cheap to copy; every accessor is
// const and works on a local copy. Only three kinds of failure exist after parse(): type_mismatch,
// integer_overflow, and unsupported_indefinite_length (as_text_view(), as_bytes_view(),
// as_array(), as_map() on an indefinite-length item). A buffer modified after parse() is a
// contract violation, see parse.h.
class ValueView {
public:
    ItemType type() const noexcept;
    bool is_null() const noexcept;
    bool is_undefined() const noexcept;

    Result<uint64_t> as_uint() const;
    Result<int64_t>  as_int() const;
    Result<bool>     as_bool() const;

    Result<std::string_view> as_text_view() const;   // zero-copy into the input
    Result<ByteView>         as_bytes_view() const;  // zero-copy into the input

    Result<ArrayView> as_array() const;
    Result<MapView>   as_map() const;

    Result<uint64_t>  tag() const;            // tag number; type_mismatch unless this item is a tag
    Result<ValueView> tagged_value() const;   // peels exactly one tag

    // Byte offset of this item in the input, for building Error.
    std::size_t offset() const noexcept { return cur_.offset(); }

private:
    friend struct detail::Access;
    explicit ValueView(const detail::Cursor& cur) noexcept : cur_(cur) {}

    detail::Cursor cur_;
};

struct MapEntryView {
    ValueView key;     // any CBOR type; the C++ type is always ValueView
    ValueView value;
};

namespace detail {

// The one door through which library code, and the library's own tests, construct views from a
// cursor and read a view's cursor. TinyCBOR state stays a private member of the views and never
// appears in a public signature; this struct is internal, not part of the API.
struct Access {
    static ValueView make_value(const Cursor& c) noexcept { return ValueView(c); }
    static const Cursor& cursor(const ValueView& v) noexcept { return v.cur_; }
    static ArrayView make_array(const Cursor& head) noexcept;   // defined after ArrayView
    static MapView make_map(const Cursor& head) noexcept;       // defined after MapView
    template <typename Iterator>
    static Iterator make_iterator(const Cursor& first, bool failed) noexcept {
        return Iterator(first, failed);
    }
};

}  // namespace detail

// Validated array: a cursor at the container head. begin() enters a copy; size() is the declared
// length, trusted after validation. Iteration is by logical item (tag chain + tagged value).
class ArrayView {
public:
    // begin() and end() have the same type, so C++17 algorithms take them; the end is an
    // iterator in its terminal state, which costs nothing to make.
    class iterator {
    public:
        using iterator_category = std::input_iterator_tag;   // operator* returns a prvalue
        using value_type        = ValueView;
        using difference_type   = std::ptrdiff_t;
        using reference         = ValueView;
        using pointer           = void;

        iterator() noexcept = default;   // at the end, like end()

        ValueView operator*() const noexcept { return detail::Access::make_value(cur_); }
        iterator& operator++() noexcept;
        iterator operator++(int) noexcept { iterator t = *this; ++*this; return t; }

        bool at_end() const noexcept;

        // Equal when both are at the end, or both at the same element.
        friend bool operator==(const iterator& a, const iterator& b) noexcept {
            return a.at_end() ? b.at_end() : !b.at_end() && a.cur_.offset() == b.cur_.offset();
        }
        friend bool operator!=(const iterator& a, const iterator& b) noexcept { return !(a == b); }

    private:
        friend struct detail::Access;
        explicit iterator(const detail::Cursor& first, bool failed) noexcept
            : cur_(first), failed_(failed) {}

        detail::Cursor cur_;
        // The iteration is over even if the cursor is not at the end: set by ++ applied at the
        // end, and when entering the container or advancing detects a contract violation (the
        // buffer modified after parse()). Debug builds assert there; release builds end here.
        // A default-constructed iterator, which end() returns, starts out over.
        bool failed_ = true;
    };

    iterator begin() const noexcept;
    iterator end() const noexcept { return {}; }
    std::size_t size() const noexcept;
    bool empty() const noexcept { return size() == 0; }
    std::size_t offset() const noexcept { return head_.offset(); }

private:
    friend struct detail::Access;
    // Built only by ValueView::as_array(), which only ever passes a definite-length head;
    // size() relies on that.
    explicit ArrayView(const detail::Cursor& head) noexcept : head_(head) {}

    detail::Cursor head_;
};

// Validated map: same shape as ArrayView; entries are key/value pairs, size() is the pair count.
class MapView {
public:
    class iterator {
    public:
        using iterator_category = std::input_iterator_tag;
        using value_type        = MapEntryView;
        using difference_type   = std::ptrdiff_t;
        using reference         = MapEntryView;
        using pointer           = void;

        iterator() noexcept = default;   // at the end, like end()

        MapEntryView operator*() const noexcept;
        iterator& operator++() noexcept;
        iterator operator++(int) noexcept { iterator t = *this; ++*this; return t; }

        bool at_end() const noexcept;

        // Equal when both are at the end, or both at the same element.
        friend bool operator==(const iterator& a, const iterator& b) noexcept {
            return a.at_end() ? b.at_end() : !b.at_end() && a.cur_.offset() == b.cur_.offset();
        }
        friend bool operator!=(const iterator& a, const iterator& b) noexcept { return !(a == b); }

    private:
        friend struct detail::Access;
        explicit iterator(const detail::Cursor& first, bool failed) noexcept
            : cur_(first), failed_(failed) {}

        detail::Cursor cur_;
        bool failed_ = true;   // as in ArrayView::iterator
    };

    iterator begin() const noexcept;
    iterator end() const noexcept { return {}; }
    std::size_t size() const noexcept;
    bool empty() const noexcept { return size() == 0; }
    std::size_t offset() const noexcept { return head_.offset(); }

private:
    friend struct detail::Access;
    // Built only by ValueView::as_map(), which only ever passes a definite-length head; size()
    // relies on that.
    explicit MapView(const detail::Cursor& head) noexcept : head_(head) {}

    detail::Cursor head_;
};

namespace detail {

inline ArrayView Access::make_array(const Cursor& head) noexcept { return ArrayView(head); }
inline MapView Access::make_map(const Cursor& head) noexcept { return MapView(head); }

}  // namespace detail
}  // namespace safeheron::cbor
