// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

/* A stand-in for another copy of upstream TinyCBOR, as installed (<tinycbor/cbor.h>):
 * upstream's include guard and names, with different definitions. Not TinyCBOR's code. */
#ifndef CBOR_H
#define CBOR_H

#ifdef __cplusplus
extern "C" {
#endif

#define CBOR_API
#define CborIndefiniteLength ((unsigned)-2)

typedef enum CborType { CborMapType = 1, CborArrayType = 2 } CborType;
typedef struct CborValue { const char *marker; } CborValue;

/* Upstream defines this in cborparser.c, with another signature. */
CBOR_API int cbor_parser_init(const char *marker, CborValue *it);
/* Upstream has this inline in cbor.h: in C++ it becomes a weak definition, which the strong one
 * of this library would replace at link time. */
CBOR_API int cbor_value_get_type(const CborValue *it);
/* Calls cbor_value_get_type from inside the library (see libcbor_style/cbor.h). */
CBOR_API int tinycbor_style_probe(void);

#ifdef __cplusplus
}
#endif

#endif /* CBOR_H */
