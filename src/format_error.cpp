// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include "cbor-codec/format_error.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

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

// Whether the code comes from decoding (entry validation, view accessors, typed mapping), so the
// error has a place in the input. Allocation failures, encoder output and state errors and
// invalid views have none.
bool has_place(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::malformed:
    case ErrorCode::truncated:
    case ErrorCode::invalid_utf8:
    case ErrorCode::trailing_data:
    case ErrorCode::nesting_too_deep:
    case ErrorCode::type_mismatch:
    case ErrorCode::integer_overflow:
    case ErrorCode::unsupported_indefinite_length:
    case ErrorCode::length_mismatch:
    case ErrorCode::missing_field:
    case ErrorCode::duplicate_field:
    case ErrorCode::duplicate_key:
    case ErrorCode::invalid_value:
    case ErrorCode::unknown_field:
        return true;
    case ErrorCode::out_of_memory:
    case ErrorCode::output_error:
    case ErrorCode::buffer_too_small:
    case ErrorCode::input_overlaps_output:
    case ErrorCode::encoder_misuse:
    case ErrorCode::too_few_items:
    case ErrorCode::too_many_items:
    case ErrorCode::invalid_view:
        return false;
    }
    return false;
}

// The type as type_mismatch names it: with its article, except null and undefined.
const char* with_article(ItemType type) noexcept {
    switch (type) {
    case ItemType::unsigned_int: return "an unsigned integer";
    case ItemType::negative_int: return "a negative integer";
    case ItemType::byte_string:  return "a byte string";
    case ItemType::text_string:  return "a text string";
    case ItemType::array:        return "an array";
    case ItemType::map:          return "a map";
    case ItemType::tag:          return "a tag";
    case ItemType::boolean:      return "a boolean";
    case ItemType::null:         return "null";
    case ItemType::undefined:    return "undefined";
    case ItemType::simple:       return "a simple value";
    case ItemType::float16:      return "a float16";
    case ItemType::float32:      return "a float32";
    case ItemType::float64:      return "a float64";
    case ItemType::integer:      return "an integer";
    case ItemType::unknown:      return "an unknown item";
    }
    return "an unknown item";
}

void append_description(std::string& out, const Error& err) {
    const char* text = "an unknown error code";
    switch (err.code) {
    case ErrorCode::malformed:        text = "the input is not well-formed CBOR"; break;
    case ErrorCode::truncated:        text = "the input ends inside an item"; break;
    case ErrorCode::invalid_utf8:     text = "a text string is not valid UTF-8"; break;
    case ErrorCode::trailing_data:    text = "bytes follow the end of the item"; break;
    case ErrorCode::nesting_too_deep:
        text = "nested deeper than the build allows (CBOR_CODEC_MAX_NESTING)";
        break;
    case ErrorCode::type_mismatch:
        out += "expected ";
        out += with_article(err.expected);
        out += ", got ";
        out += with_article(err.actual);
        return;
    case ErrorCode::integer_overflow: text = "the integer does not fit the target type"; break;
    case ErrorCode::unsupported_indefinite_length:
        text = "indefinite-length items cannot be read";
        break;
    case ErrorCode::length_mismatch:  text = "the length does not match the type"; break;
    case ErrorCode::missing_field:    text = "a required field is missing"; break;
    case ErrorCode::duplicate_field:  text = "a field appears more than once"; break;
    case ErrorCode::duplicate_key:    text = "a map key appears more than once"; break;
    case ErrorCode::invalid_value:    text = "the value is not one the type accepts"; break;
    case ErrorCode::unknown_field:    text = "a field the type does not declare"; break;
    case ErrorCode::out_of_memory:    text = "memory allocation failed"; break;
    case ErrorCode::output_error:     text = "the output container failed"; break;
    case ErrorCode::buffer_too_small: text = "the fixed buffer is too small"; break;
    case ErrorCode::input_overlaps_output:
        text = "a value to encode lies in the output's memory";
        break;
    case ErrorCode::encoder_misuse:   text = "the Encoder was used out of order"; break;
    case ErrorCode::too_few_items:    text = "a container got fewer items than declared"; break;
    case ErrorCode::too_many_items:   text = "a container got more items than declared"; break;
    case ErrorCode::invalid_view:     text = "a view has a null data() and a non-zero size"; break;
    }
    out += text;
}

bool is_ascii_digit(char c) noexcept { return c >= '0' && c <= '9'; }

bool is_ascii_letter(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// A key is written as it is when it is letters, digits, '_' and '-' only and does not start with
// a digit; any other key, the empty one included, is quoted so it cannot read as path syntax.
bool is_bare_key(std::string_view key) noexcept {
    if (key.empty() || is_ascii_digit(key.front())) return false;
    return std::all_of(key.begin(), key.end(), [](char c) {
        return is_ascii_letter(c) || is_ascii_digit(c) || c == '_' || c == '-';
    });
}

// One character of a quoted key: '"' and '\\' escaped, and control characters too, so the line
// stays one line: \n, \r and \t by name, the others as \xNN.
void append_quoted_char(std::string& out, char c) {
    const auto byte = static_cast<unsigned char>(c);
    switch (c) {
    case '"': out += "\\\""; return;
    case '\\': out += "\\\\"; return;
    case '\n': out += "\\n"; return;
    case '\r': out += "\\r"; return;
    case '\t': out += "\\t"; return;
    default: break;
    }
    if (byte < 0x20 || byte == 0x7f) {
        static constexpr char hex[] = "0123456789abcdef";
        out += "\\x";
        out += hex[byte >> 4];
        out += hex[byte & 0x0f];
        return;
    }
    out += c;
}

void append_text_key(std::string& out, const PathNode& node) {
    // A null name.data() marks a node a custom Codec added; a declared key is never null, so
    // an empty one is written field("") (see PathNode::name).
    if (node.name.data() == nullptr) {
        out += "text_field(";
        out += std::to_string(node.value);
        out += ')';
    } else if (is_bare_key(node.name)) {
        out += node.name;
    } else {
        out += "field(\"";
        for (char c : node.name) append_quoted_char(out, c);
        out += "\")";
    }
}

// `first` marks the first node of a part of the path, which takes no '.' before it. An array
// index never takes one.
void append_node(std::string& out, const PathNode& node, bool first) {
    if (node.kind == PathNode::Kind::array_index) {
        out += '[';
        out += std::to_string(node.value);
        out += ']';
        return;
    }
    if (!first) out += '.';
    switch (node.kind) {
    case PathNode::Kind::integer_key:
        out += "field(";
        out += std::to_string(node.value);
        out += ')';
        return;
    case PathNode::Kind::text_key:
        append_text_key(out, node);
        return;
    case PathNode::Kind::map_value:
    case PathNode::Kind::map_key:
        out += "entry(";
        out += std::to_string(node.value);
        out += node.kind == PathNode::Kind::map_value ? ").value" : ").key";
        return;
    case PathNode::Kind::array_index:
        return;   // written above
    }
    // A kind outside the enum, which push_outer() keeps as it is: its number and value.
    out += "node(";
    out += std::to_string(static_cast<unsigned>(node.kind));
    out += ':';
    out += std::to_string(node.value);
    out += ')';
}

// The outer part, then, when nodes were left out, the count of them and the inner part. Each
// part is written as a path of its own.
void append_path(std::string& out, const Path& path) {
    const std::size_t size  = path.size();
    const std::size_t outer = path.truncated() ? std::min(size, Path::kCapacity / 2) : size;
    for (std::size_t i = 0; i < outer; ++i) append_node(out, path[i], i == 0);
    if (!path.truncated()) return;
    const std::size_t left_out = path.depth() - size;
    out += " ... (";
    out += std::to_string(left_out);
    out += left_out == 1 ? " level" : " levels";
    out += " not recorded) ... ";
    for (std::size_t i = outer; i < size; ++i) append_node(out, path[i], i == outer);
}

}  // namespace

std::string format_error(const Error& err) {
    std::string out = to_string(err.code);
    if (has_place(err.code)) {
        out += " at ";
        // No path: nothing is said about where the item sits, only its offset.
        if (err.path.size() > 0) {
            append_path(out, err.path);
            out += ", ";
        }
        out += "offset ";
        out += std::to_string(err.offset);
    }
    out += ": ";
    append_description(out, err);
    return out;
}

}  // namespace safeheron::cbor
