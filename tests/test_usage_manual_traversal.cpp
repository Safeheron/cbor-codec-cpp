// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// USAGE.md §3.3: manual traversal with views, verbatim apart from the harness around it.
#include <gtest/gtest.h>
#include <string>
#include <vector>
#include <cbor-codec/cbor.h>
#include "hex.h"

namespace cbor = safeheron::cbor;

namespace {

struct Seen {
    std::vector<uint64_t> ids;
    std::vector<std::string> names;
    int unknown = 0;
};

Seen traverse(const std::vector<uint8_t>& bytes) {
    Seen seen;
    cbor::Result<cbor::ValueView> root = cbor::parse(bytes);   // validates the whole input once
    if (!root) return seen;

    auto map = root->as_map();                                  // Result<MapView>
    if (!map) return seen;

    for (auto entry : *map) {                                   // by value: entries are small cursors
        auto key = entry.key.as_uint();
        if (!key) continue;                                     // not an integer key: not ours
        switch (*key) {
        case 1:
            if (auto id = entry.value.as_uint()) seen.ids.push_back(*id);
            break;
        case 2:
            if (auto name = entry.value.as_text_view()) seen.names.emplace_back(*name);   // std::string_view, no copy
            break;
        default:
            ++seen.unknown;                                     // unknown field: nothing to do, the loop skips it
            break;
        }
    }
    return seen;
}

}  // namespace

TEST(UsageManualTraversal, KnownAndUnknownFields) {
    // {1: 42, 2: "alice", 3: h'0102', "x": true}
    auto in = hex("a4 01 18 2a 02 65 61 6c 69 63 65 03 42 01 02 61 78 f5");
    Seen seen = traverse(in);
    EXPECT_EQ(seen.ids, (std::vector<uint64_t>{42}));
    EXPECT_EQ(seen.names, (std::vector<std::string>{"alice"}));
    EXPECT_EQ(seen.unknown, 1);   // field 3; the text key "x" was skipped by the `continue`
}

TEST(UsageManualTraversal, InvalidInputProducesNothing) {
    auto in = hex("a1 01");   // truncated
    Seen seen = traverse(in);
    EXPECT_TRUE(seen.ids.empty());
}
