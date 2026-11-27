// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// cbor::nullable on a member that is not std::optional (USAGE.md §5.2).
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Plain {
    uint64_t a = 0;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Plain::a, cbor::nullable));
    }
};
int main() { return cbor::encode(Plain{}) ? 0 : 1; }
