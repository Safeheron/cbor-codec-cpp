// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// cbor::allow_unknown_fields() on an element table: an array has no unknown elements.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Pair {
    uint64_t id = 0;
    static constexpr auto cbor_elements() {
        return cbor::allow_unknown_fields(std::make_tuple(cbor::element(&Pair::id)));
    }
};
int main() { return cbor::decode<Pair>(cbor::ByteView{}) ? 0 : 1; }
