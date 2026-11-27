// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// A view type is not a decoding target (USAGE.md §5.1).
#include <string_view>
#include <cbor-codec/cbor.h>
namespace cbor = safeheron::cbor;
int main() { return cbor::decode<std::string_view>(cbor::ByteView{}) ? 0 : 1; }
