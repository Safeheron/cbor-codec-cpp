// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A consumer's shared object that links libcbor-codec.a statically: building it
// needs position-independent objects, and it exercises encoding (the Encoder template is
// instantiated here), parsing and views from inside the shared object.
#include <cstdint>
#include <vector>
#include <cbor-codec/cbor.h>

namespace cbor = safeheron::cbor;

// 0 when [[1], [2, 3]] encodes to 82 81 01 82 02 03 and reads back; otherwise the step that
// failed.
extern "C" int roundtrip_in_shared_object() {
    auto bytes = cbor::encode<std::vector<std::uint8_t>>(
        std::vector<std::vector<int>>{{1}, {2, 3}});
    if (!bytes) return 1;
    const std::vector<std::uint8_t> expected{0x82, 0x81, 0x01, 0x82, 0x02, 0x03};
    if (*bytes != expected) return 2;
    auto decoded = cbor::decode<std::vector<std::vector<int>>>(*bytes);
    if (!decoded) return 3;
    if (*decoded != std::vector<std::vector<int>>{{1}, {2, 3}}) return 4;
    auto root = cbor::parse(*bytes);
    if (!root) return 5;
    auto array = root->as_array();
    if (!array || array->size() != 2) return 6;
    return 0;
}
