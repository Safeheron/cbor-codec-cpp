// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A std::array is not an output container (no append() or insert()); as a fixed buffer it must be
// wrapped in MutableByteView.
#include <array>
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
int main() {
    std::array<uint8_t, 16> buf{};
    cbor::Encoder encoder(buf);
    return encoder.encode_uint(1) ? 0 : 1;
}
