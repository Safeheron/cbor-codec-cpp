// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Encoding a type whose nested member is cbor::Ignore: the error names the member
// (USAGE.md §5.1).
#include <cstdint>
#include <vector>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct CoseSign1 {
    std::vector<uint8_t> protected_header;
    cbor::Ignore         unprotected;
    static constexpr auto cbor_elements() {
        return std::make_tuple(cbor::element(&CoseSign1::protected_header),
                               cbor::element(&CoseSign1::unprotected));
    }
};
struct Outer {
    std::vector<CoseSign1> inner;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Outer::inner)); }
};
int main() { return cbor::encode(Outer{}) ? 0 : 1; }
