// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>

#include <cbor-codec/tinycbor/cbor.h>

namespace safeheron::cbor::detail {

// Self-contained TinyCBOR cursor, held by the views as a private member. A view
// carries its own SfhCborParser so that it never depends on another object being alive: only the
// input buffer must outlive it. On the view side this is the only header that includes TinyCBOR;
// the encoder's detail headers (output.h, encoder_frame.h) include it as well.
//
// Invariant 1: value.parser == &parser. TinyCBOR documents SfhCborValue's fields as private; this
// is the one place in the library that writes one of them, pinned to TinyCBOR v7.0. Every copy
// re-points the field (the compiler-generated copy would leave it pointing at the source).
//
// Invariant 2: unless the cursor is at the end of a container, `head` is the first byte of the
// item it is positioned on, as the engine saw it when it positioned the cursor (capture()). The
// engine caches what it parsed from that item's header and later re-reads the header trusting
// the cache, without bounds checks; intact() tells whether that is still safe. Copies carry
// `head` along with the SfhCborValue it describes.
struct Cursor {
    SfhCborParser  parser{};
    SfhCborValue   value{};
    const uint8_t* begin = nullptr;   // start of the input buffer, for offset()
    uint8_t        head  = 0;         // descriptor byte of the current item, see capture()

    Cursor() noexcept { rebind(); }

    Cursor(const Cursor& other) noexcept
        : parser(other.parser), value(other.value), begin(other.begin), head(other.head) {
        rebind();
    }

    Cursor& operator=(const Cursor& other) noexcept {
        parser = other.parser;
        value  = other.value;
        begin  = other.begin;
        head   = other.head;
        rebind();
        return *this;
    }

    // Moves are copies: both members are plain C structs, and copying is what re-points the
    // parser pointer. Declared so that a defaulted move, which would skip rebind(), cannot creep
    // in.
    Cursor(Cursor&& other) noexcept : Cursor(static_cast<const Cursor&>(other)) {}
    Cursor& operator=(Cursor&& other) noexcept { return *this = static_cast<const Cursor&>(other); }

    void rebind() noexcept { value.parser = &parser; }

    // Record the current item's first byte. Call right after the engine has successfully
    // positioned the cursor (parse, entering a container, advancing, peeling a tag): the engine
    // has just read that item's header with bounds checks, so the byte is inside the buffer and
    // matches the engine's cached state. No-op at the end of a container, where there is no
    // current item and the next byte may lie past the buffer.
    void capture() noexcept {
        if (!sfh_cbor_value_at_end(&value)) head = *sfh_cbor_value_get_next_byte(&value);
    }

    // True when the current item's first byte is unchanged since capture(). TinyCBOR re-reads
    // the current item's header without bounds checks, trusting its earlier parse: a rewritten
    // descriptor byte can announce a longer header (additional info 24..31: 1 to 128 bytes after
    // the descriptor, in the engine's arithmetic) and make the engine step past the end of the
    // buffer and read there. At the end of a container there is no current item, so there is
    // nothing to check.
    bool intact() const noexcept {
        return sfh_cbor_value_at_end(&value) || *sfh_cbor_value_get_next_byte(&value) == head;
    }

    // Byte offset of the item this cursor is positioned at.
    std::size_t offset() const noexcept {
        return static_cast<std::size_t>(sfh_cbor_value_get_next_byte(&value) - begin);
    }
};

}  // namespace safeheron::cbor::detail
