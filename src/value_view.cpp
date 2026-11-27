// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include "cbor-codec/value_view.h"

#include <cassert>

namespace safeheron::cbor {

namespace detail {
namespace {   // internal helpers of this file, not declared in any header

ItemType classify(const SfhCborValue& v) noexcept {
    switch (sfh_cbor_value_get_type(&v)) {
    case SfhCborIntegerType:
        return sfh_cbor_value_is_negative_integer(&v) ? ItemType::negative_int
                                                      : ItemType::unsigned_int;
    case SfhCborByteStringType: return ItemType::byte_string;
    case SfhCborTextStringType: return ItemType::text_string;
    case SfhCborArrayType:      return ItemType::array;
    case SfhCborMapType:        return ItemType::map;
    case SfhCborTagType:        return ItemType::tag;
    case SfhCborBooleanType:    return ItemType::boolean;
    case SfhCborNullType:       return ItemType::null;
    case SfhCborUndefinedType:  return ItemType::undefined;
    case SfhCborHalfFloatType:  return ItemType::float16;
    case SfhCborFloatType:      return ItemType::float32;
    case SfhCborDoubleType:     return ItemType::float64;
    case SfhCborSimpleType:     return ItemType::simple;
    default:                    return ItemType::unknown;
    }
}

// Rewriting the input buffer while views are alive is a contract violation (parse.h,
// PITFALLS.md §1.2). The result is undefined, but nothing here ever reads past the buffer: debug
// builds stop at this assert; release builds fail closed (iteration ends, accessors return
// `malformed`, size() returns 0). On the validated, unchanged input every engine call in this
// file succeeds, so only a changed buffer gets here.
void contract_violation() noexcept {
    assert(false && "input buffer modified while views were alive");
}

// The accessors' form of contract_violation(): `malformed` at the item, with the engine's own
// error code when it was the engine that noticed.
unexpected<Error> violation(std::size_t offset, SfhCborError e = SfhCborNoError) noexcept {
    contract_violation();
    Error err{ErrorCode::malformed, offset};
    err.native = static_cast<int>(e);
    return unexpected<Error>(err);
}

// Advance one logical item: the whole tag chain plus the tagged value. Returns false without
// moving when already at the end (incrementing past end is undefined for the engine: its
// sfh_cbor_assert is unreachable() under NDEBUG, so it is guarded here). Stepping over the current
// item makes the engine re-read its header unchecked, so the item's descriptor byte is checked
// first (Cursor::intact); everything past that header the engine reads with bounds checks, and
// it reports an error if what it finds there is malformed or runs out of input. Either way it is
// a contract violation: returns false without moving, and the caller ends the iteration. The
// engine steps a copy that replaces `c` only on success: a failed step leaves a half-parsed
// position whose cached state and `head` need not agree, and no view may stand there.
bool advance_item(Cursor& c) noexcept {
    if (sfh_cbor_value_at_end(&c.value)) return false;
    if (!c.intact()) {
        contract_violation();
        return false;
    }
    Cursor next = c;
    SfhCborError e = sfh_cbor_value_skip_tag(&next.value);
    if (e == SfhCborNoError) e = sfh_cbor_value_advance(&next.value);
    if (e != SfhCborNoError) {
        contract_violation();
        return false;
    }
    next.capture();
    c = next;
    return true;
}

// Enter a container: the child cursor is a copy of the head (same parser and begin) that
// TinyCBOR repositions at the first element, or at the end of an empty container.
// sfh_cbor_value_enter_container re-reads the head's header unchecked, so the head's descriptor
// byte is checked first; it also copies the head's SfhCborValue, including its parser pointer,
// into the child, so rebind afterwards. On a contract violation (see advance_item) returns
// false with `child` a plain copy of the head, never a half-entered position.
bool enter(const Cursor& head, Cursor& child) noexcept {
    child = head;
    if (!head.intact()) {
        contract_violation();
        return false;
    }
    const SfhCborError e = sfh_cbor_value_enter_container(&head.value, &child.value);
    child.rebind();
    if (e != SfhCborNoError) {
        child = head;
        contract_violation();
        return false;
    }
    child.capture();
    return true;
}

}  // namespace
}  // namespace detail

ItemType ValueView::type() const noexcept { return detail::classify(cur_.value); }
bool ValueView::is_null() const noexcept { return sfh_cbor_value_is_null(&cur_.value); }
bool ValueView::is_undefined() const noexcept { return sfh_cbor_value_is_undefined(&cur_.value); }

// Every accessor that reads the item checks its descriptor byte after the type check. Only
// stepping over a header (tagged_value(), entering, advancing) can take the engine past the
// buffer, but on a changed buffer every accessor fails the same way instead of mixing cached and
// rewritten bytes.
Result<uint64_t> ValueView::as_uint() const {
    const ItemType t = type();
    if (t != ItemType::unsigned_int) return type_mismatch(ItemType::unsigned_int, t, offset());
    if (!cur_.intact()) return detail::violation(offset());
    uint64_t v = 0;
    sfh_cbor_value_get_uint64(&cur_.value, &v);   // cannot fail: type already checked
    return v;
}

Result<int64_t> ValueView::as_int() const {
    const ItemType t = type();
    if (t != ItemType::unsigned_int && t != ItemType::negative_int) {
        return type_mismatch(ItemType::integer, t, offset());
    }
    if (!cur_.intact()) return detail::violation(offset());
    int64_t v = 0;
    const SfhCborError e = sfh_cbor_value_get_int64_checked(&cur_.value, &v);
    if (e == SfhCborErrorDataTooLarge) return fail(ErrorCode::integer_overflow, offset());
    return v;   // other errors are impossible on validated input
}

Result<bool> ValueView::as_bool() const {
    const ItemType t = type();
    if (t != ItemType::boolean) return type_mismatch(ItemType::boolean, t, offset());
    if (!cur_.intact()) return detail::violation(offset());
    bool b = false;
    sfh_cbor_value_get_boolean(&cur_.value, &b);
    return b;
}

// Only a definite-length string is contiguous, so the first chunk of TinyCBOR's chunk iteration
// is the whole string, and for the memory-backed parser the chunk pointer points into the input
// buffer (transfer_string in cborinternal_p.h). A chunked (indefinite-length) string instead
// reports unsupported_indefinite_length: returning just the first chunk would silently truncate
// the string. sfh_cbor_value_begin_string_iteration must run first: it sets the before-first-chunk
// flag that a known-length string needs, otherwise the chunk call reports no more chunks. The
// chunk call reads the header and payload with bounds checks; on the validated input it cannot
// fail, so a failure means the buffer changed past the descriptor byte: a contract violation, as
// is a changed descriptor byte, which is checked first like in every other accessor.
Result<std::string_view> ValueView::as_text_view() const {
    const ItemType t = type();
    if (t != ItemType::text_string) return type_mismatch(ItemType::text_string, t, offset());
    if (!sfh_cbor_value_is_length_known(&cur_.value)) {
        return fail(ErrorCode::unsupported_indefinite_length, offset());
    }
    if (!cur_.intact()) return detail::violation(offset());
    detail::Cursor c = cur_;
    const char* p = nullptr;
    std::size_t n = 0;
    SfhCborError e = sfh_cbor_value_begin_string_iteration(&c.value);
    if (e == SfhCborNoError) e = sfh_cbor_value_get_text_string_chunk(&c.value, &p, &n, nullptr);
    if (e != SfhCborNoError) return detail::violation(offset(), e);
    return p ? std::string_view(p, n) : std::string_view();
}

Result<ByteView> ValueView::as_bytes_view() const {
    const ItemType t = type();
    if (t != ItemType::byte_string) return type_mismatch(ItemType::byte_string, t, offset());
    if (!sfh_cbor_value_is_length_known(&cur_.value)) {
        // Without this check, sfh_cbor_value_get_byte_string_chunk below would return only the
        // first chunk, silently truncating the string.
        return fail(ErrorCode::unsupported_indefinite_length, offset());
    }
    if (!cur_.intact()) return detail::violation(offset());
    detail::Cursor c = cur_;
    const uint8_t* p = nullptr;
    std::size_t n = 0;
    SfhCborError e = sfh_cbor_value_begin_string_iteration(&c.value);
    if (e == SfhCborNoError) e = sfh_cbor_value_get_byte_string_chunk(&c.value, &p, &n, nullptr);
    if (e != SfhCborNoError) return detail::violation(offset(), e);
    return p ? ByteView(p, n) : ByteView();
}

Result<uint64_t> ValueView::tag() const {
    const ItemType t = type();
    if (t != ItemType::tag) return type_mismatch(ItemType::tag, t, offset());
    if (!cur_.intact()) return detail::violation(offset());
    SfhCborTag n = 0;
    sfh_cbor_value_get_tag(&cur_.value, &n);
    return static_cast<uint64_t>(n);
}

// Step over exactly one tag header: the cursor lands on the tagged item, which may itself be a
// tag. sfh_cbor_value_advance_fixed treats a tag as a fixed-size item and does not touch the
// container count, matching TinyCBOR's own rule that tags do not count as items. It re-reads the
// tag's header unchecked, hence the descriptor check first (see detail::advance_item).
Result<ValueView> ValueView::tagged_value() const {
    const ItemType t = type();
    if (t != ItemType::tag) return type_mismatch(ItemType::tag, t, offset());
    if (!cur_.intact()) return detail::violation(offset());
    detail::Cursor c = cur_;
    const SfhCborError e = sfh_cbor_value_advance_fixed(&c.value);
    if (e != SfhCborNoError) return detail::violation(offset(), e);
    c.capture();
    return ValueView(c);
}

Result<ArrayView> ValueView::as_array() const {
    const ItemType t = type();
    if (t != ItemType::array) return type_mismatch(ItemType::array, t, offset());
    if (!sfh_cbor_value_is_length_known(&cur_.value)) {
        return fail(ErrorCode::unsupported_indefinite_length, offset());
    }
    return detail::Access::make_array(cur_);
}

ArrayView::iterator ArrayView::begin() const noexcept {
    detail::Cursor child;
    const bool ok = detail::enter(head_, child);
    return detail::Access::make_iterator<iterator>(child, !ok);
}

// Views obtained from as_array() only point at definite-length containers: as_array() rejects an
// indefinite-length one with unsupported_indefinite_length before constructing the view. A count
// encoded in 4 or 8 bytes is re-read from the buffer, though only within the header the engine
// checked; the descriptor check keeps size() consistent with the accessors.
std::size_t ArrayView::size() const noexcept {
    if (!head_.intact()) {
        detail::contract_violation();
        return 0;
    }
    std::size_t n = 0;
    sfh_cbor_value_get_array_length(&head_.value, &n);   // definite length: cannot fail after validation
    return n;
}

ArrayView::iterator& ArrayView::iterator::operator++() noexcept {
    if (!failed_ && !detail::advance_item(cur_)) failed_ = true;
    return *this;
}

bool ArrayView::iterator::at_end() const noexcept {
    return failed_ || sfh_cbor_value_at_end(&cur_.value);
}

Result<MapView> ValueView::as_map() const {
    const ItemType t = type();
    if (t != ItemType::map) return type_mismatch(ItemType::map, t, offset());
    if (!sfh_cbor_value_is_length_known(&cur_.value)) {
        return fail(ErrorCode::unsupported_indefinite_length, offset());
    }
    return detail::Access::make_map(cur_);
}

MapView::iterator MapView::begin() const noexcept {
    detail::Cursor child;
    const bool ok = detail::enter(head_, child);
    return detail::Access::make_iterator<iterator>(child, !ok);
}

// Views obtained from as_map() likewise only point at definite-length containers: as_map()
// rejects an indefinite-length one the same way as_array() does.
std::size_t MapView::size() const noexcept {   // as ArrayView::size()
    if (!head_.intact()) {
        detail::contract_violation();
        return 0;
    }
    std::size_t n = 0;
    sfh_cbor_value_get_map_length(&head_.value, &n);   // pair count; cannot fail after validation
    return n;
}

// The value follows the key: locate it by skipping one logical item on a copy. Should that fail
// (a contract violation), the value view stays on the key, a position the engine parsed whole.
MapEntryView MapView::iterator::operator*() const noexcept {
    detail::Cursor v = cur_;
    detail::advance_item(v);
    return MapEntryView{detail::Access::make_value(cur_), detail::Access::make_value(v)};
}

MapView::iterator& MapView::iterator::operator++() noexcept {
    if (failed_) return *this;
    if (!detail::advance_item(cur_) || !detail::advance_item(cur_)) failed_ = true;
    return *this;
}

bool MapView::iterator::at_end() const noexcept {
    return failed_ || sfh_cbor_value_at_end(&cur_.value);
}

}  // namespace safeheron::cbor
