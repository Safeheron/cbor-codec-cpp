// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A descriptor naming a member of another type.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Other {
    uint64_t x = 0;
};
struct Mine {
    uint64_t y = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Other::x)); }
};
int main() { return cbor::decode<Mine>(cbor::ByteView{}) ? 0 : 1; }
