// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string_view>

namespace safeheron::cbor::detail {

// True when `text` is well-formed UTF-8 under the rule parse() applies to text strings
// (TinyCBOR's validator): RFC 3629, no overlong forms, no surrogates U+D800..U+DFFF, nothing
// above U+10FFFF. Encoder::encode_text uses it so the library never writes a text string its own
// parse() would reject.
bool is_valid_utf8(std::string_view text) noexcept;

}  // namespace safeheron::cbor::detail
