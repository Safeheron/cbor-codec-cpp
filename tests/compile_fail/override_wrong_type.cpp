// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// An override whose encode/decode do not take the member's type (USAGE.md §5.4).
#include <cstdint>
#include <string>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct ForText {
    static cbor::Result<void> encode(cbor::Encoder& e, const std::string& v) { return e.encode_text(v); }
};
struct Wrong {
    uint64_t a = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Wrong::a, ForText{})); }
};
int main() { return cbor::encode(Wrong{}) ? 0 : 1; }
