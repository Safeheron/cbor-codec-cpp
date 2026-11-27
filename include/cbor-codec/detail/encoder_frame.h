// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>

#include <cbor-codec/tinycbor/cbor.h>

namespace safeheron::cbor::detail {

enum class FrameKind : std::uint8_t { root, array, map };

// One open level of an Encoder: TinyCBOR's encoder for that level and the identity of the
// container occupying it. Frames live in the Encoder, never in the ArrayEncoder / MapEncoder
// handles, so moving a handle never moves the state TinyCBOR works on, and a stale handle is
// recognised by its serial.
struct Frame {
    SfhCborEncoder enc{};
    FrameKind      kind   = FrameKind::root;
    std::uint64_t  serial = 0;
};

// Items this level still accepts. TinyCBOR keeps SfhCborEncoder::remaining at items + 1 (the root
// starts at 2 for one item, an array of n at n + 1, a map of n pairs at 2n + 1) and decrements it
// per item, never per tag. It does not refuse a write once it reaches 1, so the Encoder checks
// this before every write. `remaining` is the one TinyCBOR internal field the encoder reads,
// pinned to v7.0 like the view cursor's (detail/cursor.h).
inline std::size_t slots_left(const Frame& f) noexcept {
    return f.enc.remaining == 0 ? 0 : f.enc.remaining - 1;
}

}  // namespace safeheron::cbor::detail
