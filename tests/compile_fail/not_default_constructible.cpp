// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Decoding a mapped type that cannot be default-constructed.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Point {
    uint64_t x;
    explicit Point(uint64_t v) : x(v) {}
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Point::x)); }
};
int main() { return cbor::decode<Point>(cbor::ByteView{}) ? 0 : 1; }
