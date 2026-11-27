// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The same key twice in one field table.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Twice {
    uint64_t a = 0;
    uint64_t b = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Twice::a), cbor::field<1>(&Twice::b));
    }
};
int main() { return cbor::decode<Twice>(cbor::ByteView{}) ? 0 : 1; }
