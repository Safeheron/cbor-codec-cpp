// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// An override whose encode does not return Result<void>.
#include <cstdint>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Flag {
    static bool encode(cbor::Encoder&, const uint64_t&) { return true; }
};
struct Wrong {
    uint64_t a = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Wrong::a, Flag{})); }
};
int main() { return cbor::encode(Wrong{}) ? 0 : 1; }
