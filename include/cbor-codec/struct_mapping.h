// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "cbor-codec/codec.h"
#include "cbor-codec/codec_fwd.h"
#include "cbor-codec/codec_std.h"
#include "cbor-codec/encoder.h"
#include "cbor-codec/error.h"
#include "cbor-codec/value_view.h"

// Struct mapping (USAGE.md §5.1-§5.2). A type describes itself with a static
// constexpr table, either
//
//     static constexpr auto cbor_fields()   { return std::make_tuple(cbor::field<1>(&T::a), ...); }
//     static constexpr auto cbor_elements() { return std::make_tuple(cbor::element(&T::a), ...); }
//
// fields map to a CBOR map (integer keys, or text keys, never both), elements to an array by
// position. Decoding builds a default-constructed T and assigns its members. A map key the field
// table does not declare is an unknown_field error, unless the table is wrapped in
// cbor::allow_unknown_fields(...).
namespace safeheron::cbor {

// Metadata for field() / element(): an explicit null on the wire decodes to an empty optional,
// and an empty optional encodes as null. Only for std::optional members.
struct nullable_t {};
inline constexpr nullable_t nullable{};

// A member that is skipped on decode (exactly one logical item, no copy, no allocation). It has
// no encode: a type with an Ignore member can only be decoded.
struct Ignore {};

template <>
struct Codec<Ignore> {
    static Result<Ignore> decode(ValueView) noexcept { return Ignore{}; }
};

namespace detail {

struct int_key_tag {};
struct text_key_tag {};
struct position_tag {};
struct no_override {};

template <typename T>
struct is_optional : std::false_type {};
template <typename T>
struct is_optional<std::optional<T>> : std::true_type {};

template <typename T>
struct unwrap_optional {
    using type = T;
};
template <typename T>
struct unwrap_optional<std::optional<T>> {
    using type = T;
};

template <typename Ptr>
struct member_of;
template <typename C, typename M>
struct member_of<M C::*> {
    using owner = C;
    using type = M;
};

template <typename... Meta>
struct find_override {
    using type = no_override;
};
template <typename M, typename... Rest>
struct find_override<M, Rest...> {
    using type = std::conditional_t<std::is_same_v<M, nullable_t>,
                                    typename find_override<Rest...>::type, M>;
};

template <typename O, typename T, typename = void>
struct override_encodes : std::false_type {};
template <typename O, typename T>
struct override_encodes<
    O, T, std::void_t<decltype(O::encode(std::declval<Encoder&>(), std::declval<const T&>()))>>
    : std::is_same<decltype(O::encode(std::declval<Encoder&>(), std::declval<const T&>())),
                   Result<void>> {};

template <typename O, typename T, typename = void>
struct override_decodes : std::false_type {};
template <typename O, typename T>
struct override_decodes<O, T, std::void_t<decltype(O::decode(std::declval<ValueView>()))>>
    : std::is_same<decltype(O::decode(std::declval<ValueView>())), Result<T>> {};

// One entry of a field or element table. `value_type` is what the Codec (or the override) sees:
// the member's type, or T for a std::optional<T> member, whose presence the table handles.
template <typename KeyTag, typename Ptr, typename Override, bool Nullable>
struct Descriptor {
    using key_kind      = KeyTag;
    using owner_type    = typename member_of<Ptr>::owner;
    using member_type   = typename member_of<Ptr>::type;
    using value_type    = typename unwrap_optional<member_type>::type;
    using override_type = Override;
    static constexpr bool optional_member = is_optional<member_type>::value;
    static constexpr bool nullable        = Nullable;
    static constexpr bool has_override    = !std::is_same_v<Override, no_override>;

    Ptr              member;
    std::int64_t     int_key;
    std::string_view text_key;
};

template <typename KeyTag, typename Ptr, typename... Meta>
constexpr auto make_descriptor(Ptr member, std::int64_t int_key, std::string_view text_key) {
    static_assert(std::is_member_object_pointer_v<Ptr>,
                  "field() and element() take a pointer to a data member, not to a member "
                  "function");
    constexpr std::size_t nullables =
        (std::size_t{0} + ... + (std::is_same_v<Meta, nullable_t> ? 1 : 0));
    static_assert(nullables <= 1, "cbor::nullable is given more than once");
    static_assert(sizeof...(Meta) - nullables <= 1,
                  "at most one Codec override per field or element");
    using D = Descriptor<KeyTag, Ptr, typename find_override<Meta...>::type, nullables == 1>;
    static_assert(!D::nullable || D::optional_member,
                  "cbor::nullable applies only to std::optional members");
    static_assert(!D::has_override ||
                      override_encodes<typename D::override_type, typename D::value_type>::value ||
                      override_decodes<typename D::override_type, typename D::value_type>::value,
                  "a Codec override needs Result<void> encode(Encoder&, const T&) or "
                  "Result<T> decode(ValueView) for the member's type (for std::optional<T>, "
                  "for T)");
    return D{member, int_key, text_key};
}

}  // namespace detail

// Map field with integer key `Key`; metadata: cbor::nullable and/or one Codec override.
template <std::int64_t Key, typename C, typename M, typename... Meta>
constexpr auto field(M C::*member, Meta...) {
    return detail::make_descriptor<detail::int_key_tag, M C::*, Meta...>(member, Key, {});
}

// Map field with text key `key`, compared bytewise.
template <typename C, typename M, typename... Meta>
constexpr auto field(std::string_view key, M C::*member, Meta...) {
    return detail::make_descriptor<detail::text_key_tag, M C::*, Meta...>(member, 0, key);
}

// Array element, by position in the table.
template <typename C, typename M, typename... Meta>
constexpr auto element(M C::*member, Meta...) {
    return detail::make_descriptor<detail::position_tag, M C::*, Meta...>(member, 0, {});
}

namespace detail {

template <typename Table>
struct AllowUnknownFields {
    Table table;
};

template <typename T>
struct allows_unknown : std::false_type {};
template <typename Table>
struct allows_unknown<AllowUnknownFields<Table>> : std::true_type {};

template <typename Table>
constexpr Table unwrap_table(Table table) {
    return table;
}
template <typename Table>
constexpr Table unwrap_table(AllowUnknownFields<Table> wrapped) {
    return wrapped.table;
}

}  // namespace detail

// Wraps a cbor_fields() table so that map keys it does not declare are skipped instead of being
// an unknown_field error:
//
//     static constexpr auto cbor_fields() {
//         return cbor::allow_unknown_fields(std::make_tuple(cbor::field<1>(&T::a), ...));
//     }
//
// The policy belongs to the table, so a derived type that defines its own table does not inherit
// it. Only for cbor_fields(): an array has no unknown elements.
template <typename... D>
constexpr detail::AllowUnknownFields<std::tuple<D...>> allow_unknown_fields(
    std::tuple<D...> table) {
    return {table};
}

namespace detail {

template <typename T, typename = void>
struct has_cbor_fields : std::false_type {};
template <typename T>
struct has_cbor_fields<T, std::void_t<decltype(T::cbor_fields())>> : std::true_type {};

template <typename T, typename = void>
struct has_cbor_elements : std::false_type {};
template <typename T>
struct has_cbor_elements<T, std::void_t<decltype(T::cbor_elements())>> : std::true_type {};

template <typename T>
inline constexpr bool is_mapped_struct_v = has_cbor_fields<T>::value || has_cbor_elements<T>::value;

// The descriptor tuple, without the allow_unknown_fields() wrapper.
template <typename T>
constexpr auto table_of() {
    if constexpr (has_cbor_fields<T>::value) {
        return unwrap_table(T::cbor_fields());
    } else {
        return unwrap_table(T::cbor_elements());
    }
}

template <typename T>
constexpr bool fields_allow_unknown() {
    if constexpr (has_cbor_fields<T>::value) {
        return allows_unknown<decltype(T::cbor_fields())>::value;
    } else {
        return false;
    }
}

template <typename T>
constexpr bool elements_allow_unknown() {
    if constexpr (has_cbor_elements<T>::value) {
        return allows_unknown<decltype(T::cbor_elements())>::value;
    } else {
        return false;
    }
}

template <typename T>
using table_t = decltype(table_of<T>());

template <typename T, std::size_t I>
using descriptor_t = std::tuple_element_t<I, table_t<T>>;

template <typename Table, typename Tag>
struct all_of_kind;
template <typename... D, typename Tag>
struct all_of_kind<std::tuple<D...>, Tag>
    : std::bool_constant<(std::is_same_v<typename D::key_kind, Tag> && ...)> {};

template <typename Table, typename Tag>
struct any_of_kind;
template <typename... D, typename Tag>
struct any_of_kind<std::tuple<D...>, Tag>
    : std::bool_constant<(std::is_same_v<typename D::key_kind, Tag> || ...)> {};

template <typename T, typename Table>
struct members_of;
template <typename T, typename... D>
struct members_of<T, std::tuple<D...>>
    : std::bool_constant<(std::is_base_of_v<typename D::owner_type, T> && ...)> {};

// True when T's table function is the very one `Owner` declares: T inherited it instead of
// declaring its own. Only function pointers of one type can be compared.
template <typename T, typename Owner>
constexpr bool table_declared_by() {
    if constexpr (std::is_same_v<T, Owner>) {
        return false;
    } else if constexpr (has_cbor_fields<T>::value) {
        if constexpr (!has_cbor_fields<Owner>::value) {
            return false;
        } else if constexpr (!std::is_same_v<decltype(&T::cbor_fields),
                                             decltype(&Owner::cbor_fields)>) {
            return false;
        } else {
            return &T::cbor_fields == &Owner::cbor_fields;
        }
    } else {
        if constexpr (!has_cbor_elements<Owner>::value) {
            return false;
        } else if constexpr (!std::is_same_v<decltype(&T::cbor_elements),
                                             decltype(&Owner::cbor_elements)>) {
            return false;
        } else {
            return &T::cbor_elements == &Owner::cbor_elements;
        }
    }
}

// A table T inherited from a base its members belong to. Encoding it would silently drop the
// members T adds. Not caught: an empty table, and a table that a middle class declares over
// members of its own base only.
template <typename T, typename Table>
struct inherits_table;
template <typename T, typename... D>
struct inherits_table<T, std::tuple<D...>>
    : std::bool_constant<(table_declared_by<T, typename D::owner_type>() || ...)> {};

template <typename Table, std::size_t... I>
constexpr bool keys_unique(const Table& table, std::index_sequence<I...>) {
    constexpr std::size_t n = sizeof...(I);
    const std::array<std::int64_t, n>     ints{std::get<I>(table).int_key...};
    const std::array<std::string_view, n> texts{std::get<I>(table).text_key...};
    for (std::size_t a = 0; a < n; ++a) {
        for (std::size_t b = a + 1; b < n; ++b) {
            if (ints[a] == ints[b] && texts[a] == texts[b]) return false;
        }
    }
    return true;
}

// Two descriptors naming the same member: only member pointers of one type can be equal.
template <typename A, typename B>
constexpr bool same_member(const A& a, const B& b) {
    if constexpr (std::is_same_v<decltype(a.member), decltype(b.member)>) {
        return a.member == b.member;
    } else {
        (void)a;
        (void)b;
        return false;
    }
}

template <std::size_t A, typename Table, std::size_t... B>
constexpr bool member_unique_after(const Table& table, std::index_sequence<B...>) {
    return ((B <= A || !same_member(std::get<A>(table), std::get<B>(table))) && ...);
}

// No member is mapped twice: decoding would assign it once per entry, an implicit last-wins.
template <typename Table, std::size_t... I>
constexpr bool members_unique(const Table& table, std::index_sequence<I...>) {
    return (member_unique_after<I>(table, std::index_sequence<I...>{}) && ...);
}

template <typename F, std::size_t... I>
constexpr bool visit_until(F&& f, std::index_sequence<I...>) {
    return (f(std::integral_constant<std::size_t, I>{}) || ...);
}

// Wraps a value whose encoding goes through a field's Codec override.
template <typename O, typename V>
struct Via {
    const V& value;
};

struct Null {};

// Named by its member pointer in compiler diagnostics, so an error points at the member.
template <auto Member, typename D>
struct member_encodable {
    static constexpr bool value =
        D::has_override ? override_encodes<typename D::override_type, typename D::value_type>::value
                        : has_codec_encode_v<typename D::value_type>;
    static_assert(value,
                  "this member cannot be encoded: its type (or its Codec override) has no "
                  "encode() returning Result<void>; a cbor::Ignore member makes the type "
                  "decode-only");
};

template <auto Member, typename D>
struct member_decodable {
    static constexpr bool value =
        D::has_override ? override_decodes<typename D::override_type, typename D::value_type>::value
                        : has_codec_decode_v<typename D::value_type>;
    static_assert(value,
                  "this member cannot be decoded: its type (or its Codec override) has no "
                  "decode()");
};

template <typename T, std::size_t... I>
constexpr bool check_encodable(std::index_sequence<I...>) {
    return (member_encodable<std::get<I>(table_of<T>()).member, descriptor_t<T, I>>::value && ...);
}

template <typename T, std::size_t... I>
constexpr bool check_decodable(std::index_sequence<I...>) {
    return (member_decodable<std::get<I>(table_of<T>()).member, descriptor_t<T, I>>::value && ...);
}

template <typename T>
constexpr std::size_t table_size_v = std::tuple_size_v<table_t<T>>;

template <typename D, typename Container, typename V>
Result<void> write_value(Container& container, const V& value) {
    if constexpr (D::has_override) {
        return container.add(Via<typename D::override_type, V>{value});
    } else {
        return container.add(value);
    }
}

template <typename D>
Result<typename D::value_type> read_value(ValueView value) {
    if constexpr (D::has_override) {
        return D::override_type::decode(value);
    } else {
        return Codec<typename D::value_type>::decode(value);
    }
}

// Assigns one member from `value`, applying the optional / nullable rules.
template <typename D, typename T>
Result<void> read_member(const D& d, T& out, ValueView value) {
    auto& member = out.*(d.member);
    if constexpr (D::nullable) {
        if (value.is_null()) {
            member.reset();
            return {};
        }
    }
    auto decoded = read_value<D>(value);
    if (!decoded) return unexpected(decoded.error());
    member = std::move(*decoded);
    return {};
}

// A declared key as the error path stores it: never a null view (see PathNode::name).
constexpr std::string_view non_null_key(std::string_view key) {
    return key.data() == nullptr ? std::string_view("") : key;
}

// The text keys of a field table with their positions in it, for StructCodec's key table.
template <typename Table, std::size_t... I>
constexpr std::array<TextKey, sizeof...(I)> text_keys_of(const Table& table,
                                                         std::index_sequence<I...>) {
    return {{TextKey{non_null_key(std::get<I>(table).text_key), I}...}};
}

// A map entry for one field: key then value. Writes nothing for an absent optional field.
template <typename D, typename T>
Result<void> write_field(MapEncoder& map, const D& d, const T& value) {
    const auto& member = value.*(d.member);
    const auto entry = [&](const auto& v) -> Result<void> {
        if constexpr (std::is_same_v<typename D::key_kind, int_key_tag>) {
            if constexpr (D::has_override) {
                return map.entry(d.int_key,
                                 Via<typename D::override_type, typename D::value_type>{v});
            } else {
                return map.entry(d.int_key, v);
            }
        } else {
            if constexpr (D::has_override) {
                return map.entry(d.text_key,
                                 Via<typename D::override_type, typename D::value_type>{v});
            } else {
                return map.entry(d.text_key, v);
            }
        }
    };
    if constexpr (D::optional_member) {
        if (!member) {
            if constexpr (D::nullable) {
                if constexpr (std::is_same_v<typename D::key_kind, int_key_tag>) {
                    return map.entry(d.int_key, Null{});
                } else {
                    return map.entry(d.text_key, Null{});
                }
            } else {
                return {};
            }
        }
        return entry(*member);
    } else {
        return entry(member);
    }
}

template <typename D, typename T>
bool field_written(const D& d, const T& value) {
    if constexpr (D::optional_member) {
        return D::nullable || (value.*(d.member)).has_value();
    } else {
        (void)d;
        (void)value;
        return true;
    }
}

template <typename T>
struct StructCodec {
    static constexpr auto table = table_of<T>();
    static constexpr std::size_t size = std::tuple_size_v<decltype(table)>;
    using indices = std::make_index_sequence<size>;
    static constexpr bool is_fields = has_cbor_fields<T>::value;
    static constexpr bool text_keys =
        is_fields && size > 0 && all_of_kind<table_t<T>, text_key_tag>::value;
    static constexpr bool allow_unknown = fields_allow_unknown<T>();

    static_assert(!(has_cbor_fields<T>::value && has_cbor_elements<T>::value),
                  "a type defines cbor_fields() or cbor_elements(), not both");
    static_assert(!is_fields || !any_of_kind<table_t<T>, position_tag>::value,
                  "cbor_fields() takes field(...) descriptors only: element(...) belongs in "
                  "cbor_elements()");
    static_assert(!is_fields || any_of_kind<table_t<T>, position_tag>::value ||
                      all_of_kind<table_t<T>, int_key_tag>::value ||
                      all_of_kind<table_t<T>, text_key_tag>::value,
                  "cbor_fields() uses one key type: all field<N>(...) or all field(\"name\", ...)");
    static_assert(is_fields || all_of_kind<table_t<T>, position_tag>::value,
                  "cbor_elements() takes element(...) descriptors only");
    static_assert(members_of<T, table_t<T>>::value,
                  "every descriptor must name a member of this type");
    static_assert(!inherits_table<T, table_t<T>>::value,
                  "a type inherits cbor_fields() / cbor_elements() from a base: declare its own "
                  "table (a one-line forward: return Base::cbor_fields();), or use a type alias "
                  "(using Alias = Base;)");
    static_assert(!is_fields || keys_unique(table, indices{}),
                  "a key appears twice in cbor_fields()");
    static_assert(members_unique(table, indices{}),
                  "a member is mapped twice in cbor_fields() / cbor_elements()");
    static_assert(!elements_allow_unknown<T>(),
                  "cbor::allow_unknown_fields() applies to cbor_fields() only: an array has no "
                  "unknown elements");

    static Result<void> encode(Encoder& encoder, const T& value) {
        static_assert(check_encodable<T>(indices{}),
                      "a member cannot be encoded: the member_encodable error names it");
        if constexpr (is_fields) {
            std::size_t count = 0;
            visit_until([&](auto i) {
                count += field_written(std::get<i>(table), value) ? 1 : 0;
                return false;
            }, indices{});
            auto map = encoder.start_map(count);
            if (!map) return unexpected(map.error());
            Result<void> r;
            visit_until([&](auto i) {
                r = write_field(*map, std::get<i>(table), value);
                return !r;
            }, indices{});
            if (!r) return r;
            return map->end();
        } else {
            auto array = encoder.start_array(size);
            if (!array) return unexpected(array.error());
            Result<void> r;
            visit_until([&](auto i) {
                r = write_element(*array, std::get<i>(table), value);
                return !r;
            }, indices{});
            if (!r) return r;
            return array->end();
        }
    }

    static Result<T> decode(ValueView value) {
        static_assert(std::is_default_constructible_v<T>,
                      "decoding default-constructs the type, then assigns its members: make it "
                      "default-constructible, or specialise cbor::Codec<T> for it");
        static_assert(check_decodable<T>(indices{}),
                      "a member cannot be decoded: the member_decodable error names it");
        if constexpr (is_fields) {
            return decode_fields(value);
        } else {
            return decode_elements(value);
        }
    }

private:
    // A text-keyed type's key table (empty otherwise). An error path refers to its entries, so
    // they need one address that lasts as long as the program: a static (inline) member.
    static constexpr auto key_table =
        text_keys_of(table, std::make_index_sequence<text_keys ? size : 0>{});

    // Adds field I's node to an error on its way out: the integer key, or the field's entry in
    // the key table, which gives the node its index and its name.
    template <std::size_t I>
    static void push_field(Error& error) noexcept {
        if constexpr (text_keys) {
            push_outer_text_key(error, key_table[I]);
        } else {
            error.push_outer(PathNode{PathNode::Kind::integer_key, std::get<I>(table).int_key});
        }
    }

    template <typename D>
    static Result<void> write_element(ArrayEncoder& array, const D& d, const T& value) {
        const auto& member = value.*(d.member);
        if constexpr (D::optional_member) {
            if (!member) {
                if constexpr (D::nullable) {
                    return array.add(Null{});
                } else {
                    return fail(ErrorCode::invalid_value);   // a position cannot be absent
                }
            }
            return write_value<D>(array, *member);
        } else {
            return write_value<D>(array, member);
        }
    }

    static Result<T> decode_fields(ValueView value) {
        auto map = value.as_map();
        if (!map) return unexpected(map.error());
        T out{};
        std::array<bool, size> seen{};
        for (auto entry : *map) {
            // The entry's key, read once: an integer for an integer table, text for a text table.
            // Any other key, and an integer outside int64_t, matches no field.
            std::int64_t int_key = 0;
            std::string_view text_key;
            bool comparable = false;
            if constexpr (text_keys) {
                if (entry.key.type() == ItemType::text_string) {
                    auto text = entry.key.as_text_view();
                    if (!text) return unexpected(text.error());
                    text_key = *text;
                    comparable = true;
                }
            } else {
                const ItemType kind = entry.key.type();
                if (kind == ItemType::unsigned_int || kind == ItemType::negative_int) {
                    if (auto n = entry.key.as_int()) {
                        int_key = *n;
                        comparable = true;
                    }
                }
            }
            Result<void> r;
            [[maybe_unused]] const bool matched = comparable && visit_until([&](auto i) {
                const auto& d = std::get<i>(table);
                const bool match = text_keys ? d.text_key == text_key : d.int_key == int_key;
                if (!match) return false;
                if (seen[i]) {
                    Error e{ErrorCode::duplicate_field, entry.key.offset()};
                    push_field<i>(e);
                    r = unexpected(e);
                    return true;
                }
                seen[i] = true;
                r = read_member(d, out, entry.value);
                if (!r) {
                    Error e = r.error();
                    push_field<i>(e);
                    r = unexpected(e);
                }
                return true;
            }, indices{});
            if (!r) return unexpected(r.error());
            // An undeclared key: skipped when the table allows it. The key is input data and
            // gets no path node; the offset locates it.
            if constexpr (!allow_unknown) {
                if (!matched) return fail(ErrorCode::unknown_field, entry.key.offset());
            }
        }
        Result<void> missing;
        visit_until([&](auto i) {
            const auto& d = std::get<i>(table);
            using D = std::decay_t<decltype(d)>;
            // Every statement sits inside a branch: code after an `if constexpr` whose branch
            // returns is unreachable in that instantiation (MSVC C4702, an error under /WX).
            if constexpr (D::optional_member) {
                // An absent optional is empty, whatever the member's default initializer says.
                if (!seen[i]) (out.*(d.member)).reset();
                return false;
            } else {
                if (seen[i]) return false;
                Error e{ErrorCode::missing_field, value.offset()};
                push_field<i>(e);
                missing = unexpected(e);
                return true;
            }
        }, indices{});
        if (!missing) return unexpected(missing.error());
        return out;
    }

    static Result<T> decode_elements(ValueView value) {
        auto array = value.as_array();
        if (!array) return unexpected(array.error());
        if (array->size() != size) return fail(ErrorCode::length_mismatch, value.offset());
        T out{};
        auto it = array->begin();
        Result<void> r;
        visit_until([&](auto i) {
            r = read_member(std::get<i>(table), out, *it);
            ++it;
            if (!r) r = at_index(r.error(), i);
            return !r;
        }, indices{});
        if (!r) return unexpected(r.error());
        return out;
    }
};

}  // namespace detail

// Every type with cbor_fields() or cbor_elements().
template <typename T>
struct Codec<T, std::enable_if_t<detail::is_mapped_struct_v<T>>> : detail::StructCodec<T> {};

template <typename O, typename V>
struct Codec<detail::Via<O, V>> {
    static Result<void> encode(Encoder& encoder, const detail::Via<O, V>& via) {
        return O::encode(encoder, via.value);
    }
};

template <>
struct Codec<detail::Null> {
    static Result<void> encode(Encoder& encoder, detail::Null) { return encoder.encode_null(); }
};

}  // namespace safeheron::cbor
