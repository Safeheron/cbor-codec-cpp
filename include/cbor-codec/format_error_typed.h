// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>

#include "cbor-codec/error.h"
#include "cbor-codec/format_error.h"

// format_error<T>() (USAGE.md §3.2): kept for existing callers. The line is the same as
// format_error(err) gives: struct decoding records the key names in the path itself, so T is
// not used.
namespace safeheron::cbor {

template <typename T>
[[nodiscard]] std::string format_error(const Error& e) {
    return format_error(e);
}

}  // namespace safeheron::cbor
