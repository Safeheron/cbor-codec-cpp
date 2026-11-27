// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Compiled as C++20 against the installed, C++17-built package: the exported target carries
// everything a downstream needs (include paths, the dependency), and the archive holds TinyCBOR
// as well.
#include <cstdint>
#include <cstring>
#include <string>
#include <tuple>
#include <vector>
#include <cbor-codec/cbor.h>

struct Point {
    int64_t     x = 0;
    std::string label;
    static constexpr auto cbor_fields() {
        return std::make_tuple(safeheron::cbor::field<1>(&Point::x),
                               safeheron::cbor::field<2>(&Point::label));
    }
};

int main() {
    namespace cbor = safeheron::cbor;
    if (std::strcmp(cbor::version(), CBOR_CODEC_EXPECTED_VERSION) != 0) return 1;
    // The installed headers and the installed library are the same version.
    if (std::strcmp(cbor::version(), CBOR_CODEC_VERSION_STRING) != 0) return 6;

    auto bytes = cbor::encode(Point{-4, "p"});
    if (!bytes) return 2;
    auto point = cbor::decode<Point>(*bytes);
    if (!point || point->x != -4 || point->label != "p") return 3;

    std::vector<uint8_t> in = {0x18, 0x2a};   // 42
    auto value = cbor::parse(in);
    if (!value || value->type() != cbor::ItemType::unsigned_int) return 4;
    auto n = value->as_uint();
    if (!n || *n != 42) return 5;
    return 0;
}
