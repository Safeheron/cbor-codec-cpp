// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// Smoke test: the dependencies, TinyCBOR, tl::expected and secure-buffer, are reachable, and TinyCBOR
// round-trips one integer.
#include <gtest/gtest.h>
#include <cbor-codec/tinycbor/cbor.h>
#include <tl/expected.hpp>
#include <secure-buffer/compat/span.h>
#include <secure-buffer/secure_bytes.h>
#include <secure-buffer/version.h>
#include <cbor-codec/cbor.h>

// This file sees TinyCBOR only through the public headers, as a consumer does. TinyCBOR's private
// headers and its build-only settings must not reach it.
#if defined(SFH_CBOR_PARSER_MAX_RECURSIONS) || defined(CBORINTERNAL_P_H) || defined(COMPILERSUPPORT_H)
#error "TinyCBOR's private headers or build-only settings reached a consumer translation unit"
#endif

TEST(Deps, TinyCborRoundTrip) {
    uint8_t buf[16];
    SfhCborEncoder enc;
    sfh_cbor_encoder_init(&enc, buf, sizeof buf, 0);
    ASSERT_EQ(sfh_cbor_encode_uint(&enc, 42), SfhCborNoError);
    const size_t n = sfh_cbor_encoder_get_buffer_size(&enc, buf);
    ASSERT_EQ(n, 2u);
    EXPECT_EQ(buf[0], 0x18);
    EXPECT_EQ(buf[1], 0x2a);

    SfhCborParser parser;
    SfhCborValue it;
    ASSERT_EQ(sfh_cbor_parser_init(buf, n, 0, &parser, &it), SfhCborNoError);
    uint64_t v = 0;
    ASSERT_EQ(sfh_cbor_value_get_uint64(&it, &v), SfhCborNoError);
    EXPECT_EQ(v, 42u);
}

TEST(Deps, SecureBuffer) {
    const safeheron::sbuf::SecureBytes bytes(3);
    EXPECT_EQ(safeheron::sbuf::span<const std::uint8_t>(bytes.data(), bytes.size()).size(), 3u);
}

TEST(Deps, Expected) {
    tl::expected<int, int> ok = 1;
    EXPECT_TRUE(ok.has_value());
}

// The secure-buffer library linked in matches the secure-buffer headers this test sees.
TEST(Deps, SecureBufferVersion) {
    EXPECT_STREQ(safeheron::sbuf::version(), SECURE_BUFFER_VERSION_STRING);
}
