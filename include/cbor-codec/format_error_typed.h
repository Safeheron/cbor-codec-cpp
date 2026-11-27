// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "cbor-codec/codec_std.h"
#include "cbor-codec/error.h"
#include "cbor-codec/format_error.h"
#include "cbor-codec/struct_mapping.h"

// format_error<T>() (USAGE.md §3.2): the error's path read through T's schema. Fields show as
// field(2) or field("module_id"), array positions as [0], a std::map entry's value as {*} and its
// key as {key} (the key itself is input data and was never recorded). Nodes the schema cannot
// explain (inside a custom Codec or a field's Codec override, or not matching it) keep their raw
// form: .field(N), .text_field(N), [N], {*}, {key}. A struct whose Codec is specialised
// explicitly counts as a custom Codec even if it has a table. The input is never re-read.
namespace safeheron::cbor {

namespace detail {

template <typename T>
struct is_std_tuple : std::false_type {};
template <typename... Ts>
struct is_std_tuple<std::tuple<Ts...>> : std::true_type {};

template <typename T>
struct sequence_element {
    using type = void;
};
template <typename T, typename A>
struct sequence_element<std::vector<T, A>> {
    using type = std::conditional_t<is_byte_v<T>, void, T>;
};
template <typename T, std::size_t N>
struct sequence_element<std::array<T, N>> {
    using type = std::conditional_t<is_byte_v<T>, void, T>;
};

template <typename T>
struct std_map_value {
    using type = void;
};
template <typename K, typename V, typename C, typename A>
struct std_map_value<std::map<K, V, C, A>> {
    using type = V;
};

template <typename T>
struct std_map_key {
    using type = void;
};
template <typename K, typename V, typename C, typename A>
struct std_map_key<std::map<K, V, C, A>> {
    using type = K;
};

// Whether T is decoded through its own table, i.e. by the default struct mapping. An explicit
// Codec<T> takes precedence over that mapping, table or not.
template <typename T>
constexpr bool decoded_by_own_table() {
    if constexpr (is_mapped_struct_v<T>) {
        return std::is_base_of_v<StructCodec<T>, Codec<T>>;
    } else {
        return false;
    }
}

inline void append_field(std::string& out, std::string_view segment) {
    if (!out.empty()) out += '.';
    out += segment;
}

inline void append_index(std::string& out, std::int64_t index) {
    out += '[';
    out += std::to_string(index);
    out += ']';
}

inline void describe_raw(std::string& out, const Path& path, std::size_t i) {
    for (; i < path.size; ++i) {
        const PathNode& n = path.nodes[i];
        switch (n.kind) {
        case PathNode::Kind::integer_key:
            append_field(out, "field(" + std::to_string(n.value) + ")");
            break;
        case PathNode::Kind::text_field_index:
            append_field(out, "text_field(" + std::to_string(n.value) + ")");
            break;
        case PathNode::Kind::array_index:
            append_index(out, n.value);
            break;
        case PathNode::Kind::map_value:
            out += "{*}";
            break;
        case PathNode::Kind::map_key:
            out += "{key}";
            break;
        }
    }
}

template <typename T>
void describe(std::string& out, const Path& path, std::size_t i);

template <typename T>
void describe_struct(std::string& out, const Path& path, std::size_t i) {
    constexpr auto table = table_of<T>();
    const PathNode& n = path.nodes[i];
    const bool matched = visit_until([&](auto k) {
        const auto& d = std::get<k>(table);
        using D = std::decay_t<decltype(d)>;
        if constexpr (std::is_same_v<typename D::key_kind, position_tag>) {
            if (n.kind != PathNode::Kind::array_index || n.value != static_cast<std::int64_t>(k)) {
                return false;
            }
            append_index(out, n.value);
        } else if constexpr (std::is_same_v<typename D::key_kind, int_key_tag>) {
            if (n.kind != PathNode::Kind::integer_key || n.value != d.int_key) return false;
            append_field(out, "field(" + std::to_string(d.int_key) + ")");
        } else {
            if (n.kind != PathNode::Kind::text_field_index ||
                n.value != static_cast<std::int64_t>(k)) {
                return false;
            }
            append_field(out, "field(\"" + std::string(d.text_key) + "\")");
        }
        if constexpr (D::has_override) {
            describe_raw(out, path, i + 1);
        } else {
            describe<typename D::value_type>(out, path, i + 1);
        }
        return true;
    }, std::make_index_sequence<std::tuple_size_v<decltype(table)>>{});
    if (!matched) describe_raw(out, path, i);
}

template <typename T, std::size_t... K>
void describe_tuple(std::string& out, const Path& path, std::size_t i, std::index_sequence<K...>) {
    const PathNode& n = path.nodes[i];
    const bool matched = n.kind == PathNode::Kind::array_index &&
        ((n.value == static_cast<std::int64_t>(K)
              ? (append_index(out, n.value),
                 describe<std::tuple_element_t<K, T>>(out, path, i + 1), true)
              : false) ||
         ...);
    if (!matched) describe_raw(out, path, i);
}

template <typename T>
void describe(std::string& out, const Path& path, std::size_t i) {
    if (i >= path.size) return;
    using U = typename unwrap_optional<T>::type;
    const PathNode& n = path.nodes[i];
    if constexpr (decoded_by_own_table<U>()) {
        describe_struct<U>(out, path, i);
    } else if constexpr (is_std_tuple<U>::value) {
        describe_tuple<U>(out, path, i, std::make_index_sequence<std::tuple_size_v<U>>{});
    } else if constexpr (!std::is_void_v<typename sequence_element<U>::type>) {
        if (n.kind != PathNode::Kind::array_index) return describe_raw(out, path, i);
        append_index(out, n.value);
        describe<typename sequence_element<U>::type>(out, path, i + 1);
    } else if constexpr (!std::is_void_v<typename std_map_value<U>::type>) {
        if (n.kind == PathNode::Kind::map_value) {
            out += "{*}";
            describe<typename std_map_value<U>::type>(out, path, i + 1);
        } else if (n.kind == PathNode::Kind::map_key) {
            out += "{key}";
            describe<typename std_map_key<U>::type>(out, path, i + 1);
        } else {
            describe_raw(out, path, i);
        }
    } else {
        describe_raw(out, path, i);
    }
}

}  // namespace detail

template <typename T>
[[nodiscard]] std::string format_error(const Error& err) {
    std::string path;
    detail::describe<T>(path, err.path, 0);
    // A truncated path lost its innermost nodes, so the marker goes at the end.
    if (err.path_truncated && err.path.size > 0) path += " ...";
    return detail::format_error_text(err, path);
}

}  // namespace safeheron::cbor
