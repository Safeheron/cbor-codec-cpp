// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// One field table, two key types (USAGE.md §5.1).
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Mixed {
    uint64_t a = 0;
    uint64_t b = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Mixed::a), cbor::field("b", &Mixed::b));
    }
};
int main() { return cbor::encode(Mixed{}) ? 0 : 1; }
