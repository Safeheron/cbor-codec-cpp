// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

// "a2 01 18 2a" -> bytes. Spaces are ignored.
inline std::vector<uint8_t> hex(const std::string& s) {
    std::vector<uint8_t> out;
    unsigned acc = 0;
    int digits = 0;
    for (char ch : s) {
        if (ch == ' ') continue;
        int d;
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
        else throw std::invalid_argument("hex: bad digit");
        acc = acc * 16 + static_cast<unsigned>(d);
        if (++digits == 2) {
            out.push_back(static_cast<uint8_t>(acc));
            acc = 0;
            digits = 0;
        }
    }
    if (digits != 0) throw std::invalid_argument("hex: odd length");
    return out;
}

// bytes -> "a2 01 18 2a", for readable failure messages and golden comparisons.
inline std::string to_hex(const std::vector<uint8_t>& bytes) {
    static const char digits[] = "0123456789abcdef";
    std::string s;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i != 0) s += ' ';
        s += digits[bytes[i] >> 4];
        s += digits[bytes[i] & 0x0f];
    }
    return s;
}
