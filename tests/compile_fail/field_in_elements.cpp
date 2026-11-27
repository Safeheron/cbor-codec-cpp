// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A field(...) descriptor in an element table.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Pair {
    uint64_t a = 0;
    static constexpr auto cbor_elements() { return std::make_tuple(cbor::field<1>(&Pair::a)); }
};
int main() { return cbor::encode(Pair{}) ? 0 : 1; }
