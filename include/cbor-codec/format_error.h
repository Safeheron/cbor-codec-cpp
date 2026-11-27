// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <string_view>

#include "cbor-codec/error.h"

namespace safeheron::cbor {

const char* to_string(ErrorCode code) noexcept;
const char* to_string(ItemType type) noexcept;

// Human-readable description for logs. Never contains input bytes. Without type information
// a text-key field is shown as its field-table index (text_field(N)), not as a wire key, and a map
// entry's value or key as map_value / map_key, without the key itself.
std::string format_error(const Error& err);

namespace detail {

// The text both format_error() overloads share; `path` is the already rendered path, empty for
// no path line.
std::string format_error_text(const Error& err, std::string_view path);

}  // namespace detail
}  // namespace safeheron::cbor
