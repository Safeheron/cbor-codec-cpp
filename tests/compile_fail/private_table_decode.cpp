// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The same private field table, seen from the decoding side.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
class Hidden {
    uint64_t a_ = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Hidden::a_)); }
};
int main() { return cbor::decode<Hidden>(cbor::ByteView{}) ? 0 : 1; }
