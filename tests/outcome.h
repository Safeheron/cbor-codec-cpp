// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>

#include <cbor-codec/format_error.h>

// "ok", or the name of the error code: compares an outcome without dereferencing a Result whose
// state is the thing under test.
template <typename R>
std::string outcome(const R& result) {
    return result.has_value() ? "ok" : safeheron::cbor::to_string(result.error().code);
}
