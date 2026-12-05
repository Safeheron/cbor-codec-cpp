// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include "cbor-codec/parse.h"

namespace safeheron::cbor {

namespace {

// SfhCborValidateNoIndeterminateLength is deliberately not passed: TinyCBOR v7.0's validator tests
// SfhCborValidateMapIsSorted with a plain `&` (cborvalidation.c:469), and that flag includes the
// SfhCborValidateNoIndeterminateLength bit, so passing this bit would also reject maps whose keys
// are not sorted by wire-byte-order, which this library does not require. Indefinite-length items
// are instead reported by the view accessors that would read them (unsupported_indefinite_length).
// SfhCborValidateCompleteData is (int)0x80000000, so the OR is a negative int; convert it
// explicitly (an implicit conversion is MSVC C4245, an error under /WX).
constexpr uint32_t kValidateFlags =
    static_cast<uint32_t>(SfhCborValidateUtf8 | SfhCborValidateCompleteData);

// The nesting limit, CMake option CBOR_CODEC_MAX_NESTING, which the build also hands to TinyCBOR
// as SFH_CBOR_PARSER_MAX_RECURSIONS: its validator rejects the container or tag at this nesting
// depth, counting the root as depth 1. The locator below mirrors it; a test pins both.
#ifndef CBOR_CODEC_MAX_NESTING
#error "CBOR_CODEC_MAX_NESTING comes from the build (CMake option of the same name)"
#endif
constexpr int kEngineMaxDepth = CBOR_CODEC_MAX_NESTING;

Error map_parse_error(SfhCborError e, std::size_t offset) noexcept {
    Error err;
    err.offset = offset;
    err.native = static_cast<int>(e);
    switch (e) {
    case SfhCborErrorUnexpectedEOF:         err.code = ErrorCode::truncated;         break;
    case SfhCborErrorGarbageAtEnd:          err.code = ErrorCode::trailing_data;     break;
    case SfhCborErrorInvalidUtf8TextString: err.code = ErrorCode::invalid_utf8;      break;
    case SfhCborErrorNestingTooDeep:        err.code = ErrorCode::nesting_too_deep;  break;
    default:                                err.code = ErrorCode::malformed;         break;
    }
    return err;
}

std::size_t position(const SfhCborValue& v, const uint8_t* begin) noexcept {
    return static_cast<std::size_t>(sfh_cbor_value_get_next_byte(&v) - begin);
}

// Walk one item and its subtree with the public cursor API, checking what sfh_cbor_value_validate
// checks, and leave `it` positioned after the item. Runs only after validation has failed, to
// find where: the engine validates an internal copy and reports no position. On failure `where`
// is the first byte of the offending item, or, when the engine ran out of input or met a bad
// header while looking for the next item, that position. Recursion is bounded by
// kEngineMaxDepth, the same bound the engine's own validator has.
SfhCborError locate(SfhCborValue& it, int depth, const uint8_t* begin,
                    std::size_t& where) noexcept {
    while (sfh_cbor_value_is_tag(&it)) {   // a tag chain consumes nesting depth, as in the engine
        where = position(it, begin);
        if (depth >= kEngineMaxDepth) return SfhCborErrorNestingTooDeep;
        const SfhCborError e = sfh_cbor_value_advance_fixed(&it);
        if (e != SfhCborNoError) {
            where = position(it, begin);
            return e;
        }
        ++depth;
    }
    where = position(it, begin);
    const bool is_string = sfh_cbor_value_is_byte_string(&it) || sfh_cbor_value_is_text_string(&it);
    if (is_string) {
        // The string's own payload: walk its chunks on a copy, so a missing payload is reported at
        // the string's start. sfh_cbor_value_validate cannot be used for this: for a string it also
        // preparses the following item, and an error there belongs to that item's position.
        SfhCborValue s = it;
        SfhCborError e = sfh_cbor_value_begin_string_iteration(&s);
        while (e == SfhCborNoError) {
            std::size_t n = 0;
            SfhCborValue next;
            if (sfh_cbor_value_is_text_string(&s)) {
                const char* p = nullptr;
                e = sfh_cbor_value_get_text_string_chunk(&s, &p, &n, &next);
            } else {
                const uint8_t* p = nullptr;
                e = sfh_cbor_value_get_byte_string_chunk(&s, &p, &n, &next);
            }
            if (e == SfhCborNoError) s = next;
        }
        if (e != SfhCborErrorNoMoreStringChunks) return e;
        // Only the UTF-8 verdict of sfh_cbor_value_validate belongs to this string; any other error
        // it reports comes from the following item and is found by sfh_cbor_value_advance below.
        if (sfh_cbor_value_is_text_string(&it)) {
            e = sfh_cbor_value_validate(&it, SfhCborValidateUtf8);
            if (e == SfhCborErrorInvalidUtf8TextString) return e;
        }
    }
    if (sfh_cbor_value_is_container(&it)) {
        if (depth >= kEngineMaxDepth) return SfhCborErrorNestingTooDeep;
        SfhCborValue child;
        SfhCborError e = sfh_cbor_value_enter_container(&it, &child);
        if (e != SfhCborNoError) {
            where = position(child, begin);
            return e;
        }
        while (!sfh_cbor_value_at_end(&child)) {
            e = locate(child, depth + 1, begin, where);
            if (e != SfhCborNoError) return e;
        }
        e = sfh_cbor_value_leave_container(&it, &child);   // preparses the item after the container
        if (e != SfhCborNoError) where = position(it, begin);
        return e;
    }
    const SfhCborError e =
        sfh_cbor_value_advance(&it);   // scalar or string: preparses the next item
    if (e != SfhCborNoError) where = position(it, begin);
    return e;
}

}  // namespace

Result<ValueView> parse(ByteView input) noexcept {
    if (input.empty()) {   // data() may be nullptr; same outcome as the engine's EOF, without the pointer arithmetic
        return unexpected(map_parse_error(SfhCborErrorUnexpectedEOF, 0));
    }
    // A null pointer with a non-zero size breaks the span's precondition: reported, never read.
    if (input.data() == nullptr) return unexpected(Error{ErrorCode::invalid_view, 0});
    detail::Cursor c;
    c.begin = input.data();
    const SfhCborError init =
        sfh_cbor_parser_init(input.data(), input.size(), 0, &c.parser, &c.value);
    c.rebind();
    if (init != SfhCborNoError)
        return unexpected(map_parse_error(init, c.offset()));   // root header

    const SfhCborError verdict = sfh_cbor_value_validate(&c.value, kValidateFlags);
    if (verdict == SfhCborNoError) {
        c.capture();   // the root's descriptor byte, for the views' buffer-unchanged check
        return detail::Access::make_value(c);
    }

    // Failure path only: find the position. The engine's verdict stays authoritative for the
    // code. If the walk finds nothing wrong inside the root item, what remains is trailing data;
    // should the walk and the engine ever disagree beyond that, the offset is left at 0.
    detail::Cursor w = c;
    std::size_t where = 0;
    if (locate(w.value, 1, w.begin, where) == SfhCborNoError) {
        where = (w.offset() != input.size()) ? w.offset() : 0;
    }
    return unexpected(map_parse_error(verdict, where));
}

}  // namespace safeheron::cbor
