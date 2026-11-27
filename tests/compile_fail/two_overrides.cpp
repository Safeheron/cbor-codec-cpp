// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// More than one Codec override on one field (USAGE.md §5.4).
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct AsUint {
    static cbor::Result<void> encode(cbor::Encoder& e, const uint64_t& v) { return e.encode_uint(v); }
};
struct Two {
    uint64_t a = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Two::a, AsUint{}, AsUint{}));
    }
};
int main() { return cbor::encode(Two{}) ? 0 : 1; }
