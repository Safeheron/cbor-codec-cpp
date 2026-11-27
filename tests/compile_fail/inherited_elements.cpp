// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The same for an element table.
#include <cstdint>
#include <string>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
struct Base {
    uint64_t id = 0;
    static constexpr auto cbor_elements() { return std::make_tuple(cbor::element(&Base::id)); }
};
struct Child : Base {
    std::string secret;
};
int main() { return cbor::decode<Child>(cbor::ByteView{}) ? 0 : 1; }
