// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include "cbor-codec/detail/utf8.h"

#include <cstdint>

namespace safeheron::cbor::detail {

bool is_valid_utf8(std::string_view text) noexcept {
    const auto* p = reinterpret_cast<const unsigned char*>(text.data());
    const auto* const end = p + text.size();
    while (p < end) {
        const std::uint32_t lead = *p++;
        if (lead < 0x80) continue;
        int extra = 0;
        std::uint32_t min = 0;
        std::uint32_t cp = 0;
        if (lead < 0xC2) {
            return false;   // a continuation byte, or the lead of an overlong 2-byte form
        } else if (lead < 0xE0) {
            extra = 1;
            min = 0x80;
            cp = lead & 0x1F;
        } else if (lead < 0xF0) {
            extra = 2;
            min = 0x800;
            cp = lead & 0x0F;
        } else if (lead < 0xF5) {
            extra = 3;
            min = 0x10000;
            cp = lead & 0x07;
        } else {
            return false;
        }
        if (end - p < extra) return false;
        for (int i = 0; i < extra; ++i) {
            const std::uint32_t b = *p++;
            if ((b & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (b & 0x3F);
        }
        if (cp < min || (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) return false;
    }
    return true;
}

}  // namespace safeheron::cbor::detail
