// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A descriptor naming a member function instead of a data member.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Getter {
    uint64_t a = 0;
    uint64_t get() const { return a; }
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Getter::get)); }
};
int main() { return cbor::encode(Getter{}) ? 0 : 1; }
