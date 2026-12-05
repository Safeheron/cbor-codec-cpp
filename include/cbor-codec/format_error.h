// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>

#include "cbor-codec/error.h"

namespace safeheron::cbor {

const char* to_string(ErrorCode code) noexcept;
const char* to_string(ItemType type) noexcept;

// Human-readable description for logs, on one line (USAGE.md §3.2):
//   <code> at <path>, offset <n>: <description>
//   <code> at offset <n>: <description>      (no path recorded)
//   <code>: <description>                    (encoding, allocation and invalid-view errors;
//                                             invalid_utf8 and invalid_value from encoding
//                                             show "at offset 0", as they share decoding's codes)
// Never contains input bytes: path names come from the types' own field tables, and a map entry
// is shown by its position, entry(N).key / entry(N).value. Format an error before the module that
// produced it is unloaded: its text-key nodes refer to that module's field tables.
std::string format_error(const Error& err);

}  // namespace safeheron::cbor
