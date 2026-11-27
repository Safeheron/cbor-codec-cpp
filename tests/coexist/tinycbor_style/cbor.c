// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

/* The upstream-TinyCBOR stand-in (see tinycbor/cbor.h). */
#include "tinycbor/cbor.h"

int cbor_parser_init(const char *marker, CborValue *it)
{
    it->marker = marker;
    return 7;
}

int cbor_value_get_type(const CborValue *it)
{
    return it->marker ? CborMapType : CborArrayType;
}

int tinycbor_style_probe(void)
{
    CborValue it;
    cbor_parser_init("probe", &it);
    return cbor_value_get_type(&it);
}
