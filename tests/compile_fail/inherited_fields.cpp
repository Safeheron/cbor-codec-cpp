// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A derived type that adds a member but declares no table of its own: encoding would silently
// drop the member.
#include <cstdint>
#include <string>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Base {
    uint64_t id = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Base::id)); }
};
struct Child : Base {
    std::string secret;
};
int main() { return cbor::encode(Child{}) ? 0 : 1; }
