// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include "cbor-codec/version.h"

namespace safeheron::cbor {

// Defined here, not inline in the header: it reports the version this library was built from.
const char* version() noexcept { return CBOR_CODEC_VERSION_STRING; }

}  // namespace safeheron::cbor
