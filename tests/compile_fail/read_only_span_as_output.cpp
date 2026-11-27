// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A read-only view passed to encode_to() as output picks the container overload, which rejects
// it: a fixed buffer is a writable span (MutableByteView).
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
int main() {
    const uint8_t buf[16] = {};
    cbor::ByteView view(buf);
    return cbor::encode_to(uint64_t{1}, view) ? 0 : 1;
}
