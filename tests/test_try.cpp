// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <string>
#include <cbor-codec/error.h>
#include <cbor-codec/try.h>

namespace cbor = safeheron::cbor;

namespace {

cbor::Result<int> half(int v) {
    if (v % 2 != 0) return cbor::fail(cbor::ErrorCode::invalid_value, static_cast<size_t>(v));
    return v / 2;
}

cbor::Result<void> check(int v) {
    if (v < 0) return cbor::fail(cbor::ErrorCode::integer_overflow);
    return {};
}

// Propagates a Result<void> failure from a function returning Result<std::string>.
cbor::Result<std::string> use_try(int v) {
    CBOR_TRY(check(v));
    return std::string("ok");
}

// Propagates and unwraps a Result<int> into a differently typed Result.
cbor::Result<std::string> use_try_assign(int v) {
    CBOR_TRY_ASSIGN(h, half(v));
    return std::to_string(h);
}

}  // namespace

TEST(Try, PassesThroughOnSuccess) {
    EXPECT_EQ(*use_try(1), "ok");
    EXPECT_EQ(*use_try_assign(8), "4");
}

TEST(Try, ReturnsTheErrorUnchanged) {
    auto r = use_try(-1);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::integer_overflow);

    auto r2 = use_try_assign(7);
    ASSERT_FALSE(r2.has_value());
    EXPECT_EQ(r2.error().code, cbor::ErrorCode::invalid_value);
    EXPECT_EQ(r2.error().offset, 7u);
}
