// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Decoding a std::array whose element type cannot be default-constructed.
#include <array>
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Id {
    explicit Id(uint64_t v) : value(v) {}
    uint64_t value;
};
template <>
struct cbor::Codec<Id> {
    static cbor::Result<Id> decode(cbor::ValueView v) {
        auto n = v.as_uint();
        if (!n) return cbor::unexpected(n.error());
        return Id(*n);
    }
};
int main() { return cbor::decode<std::array<Id, 2>>(cbor::ByteView{}) ? 0 : 1; }
