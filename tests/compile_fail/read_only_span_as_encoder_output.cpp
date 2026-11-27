// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A fixed-length read-only span given to an Encoder as output picks the container constructor,
// which rejects it: a fixed buffer is a writable span.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
int main() {
    const uint8_t buf[16] = {};
    safeheron::sbuf::span<const uint8_t, 16> view(buf);
    cbor::Encoder enc(view);
    return enc.encode_uint(1) ? 0 : 1;
}
