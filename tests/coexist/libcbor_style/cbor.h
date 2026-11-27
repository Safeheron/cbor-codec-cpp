// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

/* A stand-in for libcbor's <cbor.h>: the same header name and include guard, and
 * three functions that libcbor defines under the same names as upstream TinyCBOR, with libcbor's
 * signatures. Not libcbor's code. */
#ifndef LIBCBOR_H_
#define LIBCBOR_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Each writes one CBOR head into the buffer and returns its length, or 0 if it does not fit. */
size_t cbor_encode_uint(uint64_t value, unsigned char *buffer, size_t buffer_size);
size_t cbor_encode_tag(uint64_t value, unsigned char *buffer, size_t buffer_size);
size_t cbor_encode_null(unsigned char *buffer, size_t buffer_size);

/* Calls cbor_encode_uint from inside the library, as libcbor's serializer does: in a shared
 * library that call goes through the dynamic linker, which binds it to whichever cbor_encode_uint
 * the program offers first. */
size_t libcbor_style_serialize_uint(uint64_t value, unsigned char *buffer, size_t buffer_size);

#ifdef __cplusplus
}
#endif

#endif /* LIBCBOR_H_ */
