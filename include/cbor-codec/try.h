// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

// Optional error-propagation helpers. Both expand to a return on failure, so they can only be
// used inside a function that returns a cbor::Result<...>. CBOR_TRY_ASSIGN declares `var` in the
// enclosing scope and therefore cannot be used as the body of an unbraced if/for.

#include <utility>

#include "cbor-codec/error.h"

#define CBOR_TRY(expr)                                                                   \
    do {                                                                                 \
        auto&& cbor_try_result_ = (expr);                                                \
        if (!cbor_try_result_) {                                                         \
            return ::safeheron::cbor::unexpected(std::move(cbor_try_result_).error());  \
        }                                                                                \
    } while (0)

#define CBOR_TRY_ASSIGN(var, expr)                                                       \
    auto cbor_try_tmp_##var = (expr);                                                    \
    if (!cbor_try_tmp_##var) {                                                           \
        return ::safeheron::cbor::unexpected(std::move(cbor_try_tmp_##var).error());    \
    }                                                                                    \
    auto var = *std::move(cbor_try_tmp_##var)
