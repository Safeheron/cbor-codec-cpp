// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// TinyCBOR's C header, which the view headers include, declares a global enum ::SfhCborType. The
// library's item-type enum has a different name, so a using-directive makes neither name
// ambiguous.
#include <gtest/gtest.h>
#include <cbor-codec/tinycbor/cbor.h>
#include <cbor-codec/cbor.h>

using namespace safeheron::cbor;

TEST(Names, ItemTypeCoexistsWithTinyCborUnderUsingDirective) {
    const ItemType ours = ItemType::map;
    const SfhCborType theirs = SfhCborMapType;   // TinyCBOR's global enum, written unqualified
    EXPECT_EQ(ours, ItemType::map);
    EXPECT_EQ(theirs, SfhCborMapType);
    EXPECT_STREQ(to_string(ours), "map");
}
