// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

/* The libcbor stand-in (see cbor.h). */
#include "cbor.h"

static size_t encode_head(unsigned major, uint64_t value, unsigned char *buffer, size_t buffer_size)
{
    unsigned char head[9];
    size_t n;
    if (value < 24) {
        head[0] = (unsigned char)(major << 5 | value);
        n = 1;
    } else {
        unsigned bytes = value <= 0xff ? 1 : value <= 0xffff ? 2 : value <= 0xffffffffu ? 4 : 8;
        unsigned i;
        head[0] = (unsigned char)(major << 5 | (bytes == 1 ? 24 : bytes == 2 ? 25 : bytes == 4 ? 26 : 27));
        for (i = 0; i < bytes; ++i)
            head[1 + i] = (unsigned char)(value >> (8 * (bytes - 1 - i)));
        n = 1 + bytes;
    }
    if (n > buffer_size)
        return 0;
    for (size_t i = 0; i < n; ++i)
        buffer[i] = head[i];
    return n;
}

size_t cbor_encode_uint(uint64_t value, unsigned char *buffer, size_t buffer_size)
{
    return encode_head(0, value, buffer, buffer_size);
}

size_t cbor_encode_tag(uint64_t value, unsigned char *buffer, size_t buffer_size)
{
    return encode_head(6, value, buffer, buffer_size);
}

size_t cbor_encode_null(unsigned char *buffer, size_t buffer_size)
{
    if (buffer_size < 1)
        return 0;
    buffer[0] = 0xf6;
    return 1;
}

size_t libcbor_style_serialize_uint(uint64_t value, unsigned char *buffer, size_t buffer_size)
{
    return cbor_encode_uint(value, buffer, buffer_size);
}
