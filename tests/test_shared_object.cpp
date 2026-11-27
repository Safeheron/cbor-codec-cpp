// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The library linked statically into a shared object works from there.
#include <gtest/gtest.h>

extern "C" int roundtrip_in_shared_object();

TEST(SharedObject, RoundTripsFromInsideASharedObject) {
    EXPECT_EQ(roundtrip_in_shared_object(), 0);
}
