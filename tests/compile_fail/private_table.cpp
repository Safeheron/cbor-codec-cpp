// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A field table the library cannot see: cbor_fields() is private.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
class Hidden {
    uint64_t a_ = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Hidden::a_)); }
};
int main() { return cbor::encode(Hidden{}) ? 0 : 1; }
