// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// cbor::nullable given twice on one field.
#include <cstdint>
#include <optional>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Twice {
    std::optional<uint64_t> a;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Twice::a, cbor::nullable, cbor::nullable));
    }
};
int main() { return cbor::encode(Twice{}) ? 0 : 1; }
