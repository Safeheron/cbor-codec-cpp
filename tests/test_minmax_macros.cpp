// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// <windows.h> without NOMINMAX defines function-like min and max macros. A program that includes
// it before the library's headers must still compile, so the headers never write min( or max(
// where such a macro could expand. Compiled, never linked or run. The standard and dependency
// headers come first: their include guards keep them from being read again under the macros,
// so only the library's own headers meet them.
#include <algorithm>
#include <array>
#include <cassert>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include <secure-buffer/compat/span.h>
#include <tl/expected.hpp>

#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))

#include <cbor-codec/cbor.h>
#include <cbor-codec/try.h>
