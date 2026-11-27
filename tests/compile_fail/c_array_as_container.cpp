// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A C array passed to encode_to() picks the container overload, which rejects it; as a fixed
// buffer it must be wrapped in MutableByteView.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
int main() {
    uint8_t buf[16] = {};
    return cbor::encode_to(uint64_t{1}, buf) ? 0 : 1;
}
