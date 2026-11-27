// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A type with both cbor_fields() and cbor_elements() (USAGE.md §5.1).
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Both {
    uint64_t a = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Both::a)); }
    static constexpr auto cbor_elements() { return std::make_tuple(cbor::element(&Both::a)); }
};
int main() { return cbor::encode(Both{}) ? 0 : 1; }
