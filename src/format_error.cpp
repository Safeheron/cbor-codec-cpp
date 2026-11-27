// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include "cbor-codec/format_error.h"

namespace safeheron::cbor {

const char* to_string(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::malformed:         return "malformed";
    case ErrorCode::truncated:         return "truncated";
    case ErrorCode::invalid_utf8:      return "invalid_utf8";
    case ErrorCode::trailing_data:     return "trailing_data";
    case ErrorCode::nesting_too_deep:  return "nesting_too_deep";
    case ErrorCode::type_mismatch:     return "type_mismatch";
    case ErrorCode::integer_overflow:  return "integer_overflow";
    case ErrorCode::unsupported_indefinite_length: return "unsupported_indefinite_length";
    case ErrorCode::length_mismatch:   return "length_mismatch";
    case ErrorCode::missing_field:     return "missing_field";
    case ErrorCode::duplicate_field:   return "duplicate_field";
    case ErrorCode::duplicate_key:     return "duplicate_key";
    case ErrorCode::invalid_value:     return "invalid_value";
    case ErrorCode::unknown_field:     return "unknown_field";
    case ErrorCode::out_of_memory:     return "out_of_memory";
    case ErrorCode::output_error:      return "output_error";
    case ErrorCode::buffer_too_small:  return "buffer_too_small";
    case ErrorCode::input_overlaps_output: return "input_overlaps_output";
    case ErrorCode::encoder_misuse:    return "encoder_misuse";
    case ErrorCode::too_few_items:     return "too_few_items";
    case ErrorCode::too_many_items:    return "too_many_items";
    case ErrorCode::invalid_view:      return "invalid_view";
    }
    return "unknown_error";
}

const char* to_string(ItemType type) noexcept {
    switch (type) {
    case ItemType::unsigned_int: return "unsigned integer";
    case ItemType::negative_int: return "negative integer";
    case ItemType::byte_string:  return "byte string";
    case ItemType::text_string:  return "text string";
    case ItemType::array:        return "array";
    case ItemType::map:          return "map";
    case ItemType::tag:          return "tag";
    case ItemType::boolean:      return "boolean";
    case ItemType::null:         return "null";
    case ItemType::undefined:    return "undefined";
    case ItemType::simple:       return "simple value";
    case ItemType::float16:      return "float16";
    case ItemType::float32:      return "float32";
    case ItemType::float64:      return "float64";
    case ItemType::integer:      return "integer";
    case ItemType::unknown:      return "unknown";
    }
    return "unknown";
}

namespace {

void append_node(std::string& out, const PathNode& n) {
    switch (n.kind) {
    case PathNode::Kind::integer_key:      out += "field(";      break;
    case PathNode::Kind::text_field_index: out += "text_field("; break;
    case PathNode::Kind::array_index:      out += "index(";      break;
    case PathNode::Kind::map_value:        out += "map_value";   return;   // has no value
    case PathNode::Kind::map_key:          out += "map_key";     return;   // has no value
    }
    out += std::to_string(n.value);
    out += ')';
}

}  // namespace

std::string format_error(const Error& err) {
    std::string path;
    for (std::size_t i = 0; i < err.path.size; ++i) {
        if (i > 0) path += " / ";
        append_node(path, err.path.nodes[i]);
    }
    // A truncated path lost its innermost nodes, so the marker goes at the end.
    if (err.path_truncated && err.path.size > 0) path += " / ...";
    return detail::format_error_text(err, path);
}

namespace detail {

std::string format_error_text(const Error& err, std::string_view path) {
    std::string out = to_string(err.code);
    out += " at offset ";
    out += std::to_string(err.offset);

    if (!path.empty()) {
        out += "\n  path: ";
        out += path;
    }
    if (err.code == ErrorCode::type_mismatch) {
        out += "\n  expected: ";
        out += to_string(err.expected);
        out += "\n  actual: ";
        out += to_string(err.actual);
    }
    if (err.code == ErrorCode::malformed && err.native != 0) {
        out += "\n  native: ";
        out += std::to_string(err.native);
    }
    return out;
}

}  // namespace detail
}  // namespace safeheron::cbor
