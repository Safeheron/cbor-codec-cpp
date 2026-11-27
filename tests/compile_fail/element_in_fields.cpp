// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// An element(...) descriptor in a field table.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Record {
    uint64_t a = 0;
    uint64_t b = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Record::a), cbor::element(&Record::b));
    }
};
int main() { return cbor::encode(Record{}) ? 0 : 1; }
