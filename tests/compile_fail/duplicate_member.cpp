// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The same member under two keys: decoding would be an implicit last-wins.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Alias {
    uint64_t id = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Alias::id), cbor::field<5>(&Alias::id));
    }
};
int main() { return cbor::decode<Alias>(cbor::ByteView{}) ? 0 : 1; }
