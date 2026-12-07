# cbor-codec-cpp Usage Guide

> **Status: 0.x.** Until 1.0, any minor release may change the API.

The library targets C++17. It encodes in a single pass and reports expected errors through `Result<T>`. Typed decoding produces C++ objects that own their data; views give zero-copy access, and the caller keeps the input buffer alive for them. Types of your own plug in through `Codec<T>`, and a single field or element can be given a Codec of its own.

**How to read this guide**

| To | See |
| --- | --- |
| Choose an API and encode and decode for the first time | [1. Choosing an API](#1-choosing-an-api), [2. Quick Start](#2-quick-start) |
| Decode objects, traverse views, understand errors and lifetimes | [3. Decoding](#3-decoding) |
| Encode into a container or buffer, build CBOR by hand | [4. Encoding](#4-encoding) |
| Look up type mappings, write and override Codecs | [5. Type Mapping and Custom Codecs](#5-type-mapping-and-custom-codecs) |
| Use secure memory containers | [6. Working with secure-buffer-cpp](#6-working-with-secure-buffer-cpp) |
| See several structures and APIs used together | [7. Worked Example: AWS Nitro Attestation Document](#7-worked-example-aws-nitro-attestation-document) |
| Know the limits and the candidates for later versions | [8. Limits](#8-limits), [Appendix A](#appendix-a-candidates-for-later-versions) |
| Check against common misuse that compiles | [PITFALLS.md](PITFALLS.md) |

**Conventions in the examples**

- Every example uses the namespace alias `namespace cbor = safeheron::cbor;`.
- The quick start gives complete programs; later snippets show only the topic at hand, and reuse the types and variables of the example they belong to.
- `log()`, `receive()`, `use()` and the like stand for the application's own logic; external types and functions come from their own projects. `SecureBytes` comes from secure-buffer-cpp: include its header and declare `using safeheron::sbuf::SecureBytes;` first.
- `CBOR_TRY` / `CBOR_TRY_ASSIGN` need the optional header `<cbor-codec/try.h>`, and must be used inside a function that returns `cbor::Result<…>`. See [§2.2](#22-checking-and-propagating-errors).

## 1. Choosing an API

| Use case | Recommended API |
| --- | --- |
| Encode a C++ object to CBOR bytes | `cbor::encode(value)`, which outputs a `std::vector<uint8_t>`; for another container, `encode<Out>(value)` |
| Decode CBOR into a C++ object | `cbor::decode<T>(bytes)` |
| Look at or traverse a CBOR structure directly | `cbor::parse(bytes)`, which returns a view |
| Keep the encoding in memory that is wiped on destruction | `cbor::encode<SecureBytes>(value)` |
| Access a CBOR byte string without copying | a view's `as_bytes_view()`; follow the lifetime rules for views |
| Write into a fixed-size buffer | `cbor::encode_to(value, cbor::MutableByteView(buffer))` |
| Write into a custom byte container | `cbor::encode_to(value, out)`; the container's requirements are in [§4.5](#45-custom-byte-containers) |

**Two basic rules:**

- **The result of typed decoding owns its data.** The object `decode<T>(bytes)` returns does not refer to the input buffer; whether a field uses secure memory depends on its C++ type.
- **A view does not own the input, and copies nothing on access.** While a view, or any view derived from it, is in use, the input buffer must stay alive and unchanged.

`cbor::ByteView` (read-only) and `cbor::MutableByteView` (writable, used as a fixed buffer) are aliases of secure-buffer-cpp's `sbuf::span<const uint8_t>` and `sbuf::span<uint8_t>`: Safeheron's libraries share this one view type and pass it between each other without conversion. A view owns no memory; its members (`operator[]`, `first()`, `subspan()` and so on) and their preconditions are described in secure-buffer's USAGE, under "Views: sbuf::span". `parse()`, `decode<T>()` and `Encoder::encode_bytes()` take contiguous byte containers directly, without copying any bytes: `std::vector<uint8_t, Alloc>` (`SecureBytes` included), `std::array<uint8_t, N>`, C arrays, and `sbuf::span` of any length. A view itself cannot be constructed from a container: to construct one yourself, or to pass a container to a function whose parameter is a `ByteView`, write `cbor::ByteView(v.data(), v.size())`; a C array or a `std::array` can be passed straight to `cbor::ByteView(arr)` or `cbor::MutableByteView(arr)`. A temporary container used as input must be used up within the same statement; when a view is kept, its underlying storage must stay alive.

**C++20 code and `std::span`.** The library does not single out `std::span`; the code below works by the general rules:

```cpp
std::vector<uint8_t> frame = receive();
std::span<const uint8_t> in = frame;                        // a view of frame, which stays alive
auto msg  = cbor::decode<Msg>(in);                          // taken like any container
auto root = cbor::parse(in);                                // an lvalue span
auto part = cbor::parse(cbor_in(in.subspan(4)));            // a temporary span: see cbor_in below

std::span<uint8_t> out = tx_buffer();
auto n = cbor::encode_to(*msg, cbor::MutableByteView(out.data(), out.size()));   // a fixed buffer

auto bytes = root->as_bytes_view();                         // a ByteView (sbuf::span)
std::span<const uint8_t> s = as_std(*bytes);                // back to std::span: see as_std below
```

A downstream project can define three conversion functions to handle spans the same way everywhere:

```cpp
// Views and lvalues only: a temporary container would be gone before parse()'s result is used.
template <std::ranges::contiguous_range R>
    requires std::ranges::borrowed_range<R>
cbor::ByteView cbor_in(R&& r) { return cbor::ByteView(std::ranges::data(r), std::ranges::size(r)); }

inline cbor::MutableByteView cbor_out(std::span<uint8_t> s) { return cbor::MutableByteView(s.data(), s.size()); }

inline std::span<const uint8_t> as_std(cbor::ByteView v) { return {v.data(), v.size()}; }
```

`cbor_in` takes only views and lvalues: passing it a temporary container, as in `cbor_in(read_file())`, is a compile error. `cbor_out`'s parameter, `std::span<uint8_t>`, does not take a temporary container to begin with. Writing `cbor::ByteView(c.data(), c.size())` directly has no such check: it compiles for a temporary container too, but the container is destroyed at the end of the statement, and the view is left dangling. `sbuf::span`'s iterator is a class, so in C++20 a view is not a contiguous range, and a `std::span` cannot be constructed from it directly: go through `data()` and `size()`, or use `as_std`.

To encode a `std::span<const uint8_t>` field as a byte string, the downstream project specializes `cbor::Codec<std::span<const std::uint8_t>>` itself, and calls `encoder.encode_bytes(bytes)` in `encode()`: `encode_bytes()` takes contiguous byte containers, `std::span` included. See [§5.3](#53-custom-codecs).

## 2. Quick Start

### 2.1 Defining a Type and Making a Round Trip

A struct declares a map field table through `cbor_fields()`, which maps CBOR keys to C++ members:

```cpp
#include <cbor-codec/cbor.h>

#include <cassert>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace cbor = safeheron::cbor;

struct User {
    uint64_t id;
    std::string name;
    std::optional<std::vector<uint8_t>> avatar;

    static constexpr auto cbor_fields() {
        return std::make_tuple(
            cbor::field<1>(&User::id),
            cbor::field<2>(&User::name),
            cbor::field<3>(&User::avatar));
    }
};

int main() {
    User u{42, "alice", std::nullopt};

    auto bytes = cbor::encode(u);  // Result<std::vector<uint8_t>>
    if (!bytes) {
        std::cerr << cbor::format_error(bytes.error()) << '\n';
        return 1;
    }
    // Encodes as {1: 42, 2: "alice"}; avatar is empty, so field 3 is omitted.
    // Bytes: a2 01 18 2a 02 65 61 6c 69 63 65

    auto back = cbor::decode<User>(*bytes);  // Result<User>
    if (!back) {
        std::cerr << cbor::format_error(back.error()) << '\n';
        return 1;
    }
    assert(back->id == u.id && back->name == u.name && !back->avatar);
    return 0;
}
```

The field table describes the struct as a map: no base class, type registration or generated code is needed. `field<N>(&T::m, ...)` can also declare `cbor::nullable` or give the field a Codec of its own; see [§5.2](#52-optional-and-nullable) and [§5.4](#54-external-types-and-field-level-codec-overrides).

### 2.2 Checking and Propagating Errors

On success, a `Result<T>` gives its value through `*r` or `r->`; on failure, `r.error()` gives the error. Use the value only after success. A `Result<void>` only tells success from failure, and holds no value.

In a function that returns `Result<…>`, helper macros return the error early:

```cpp
#include <cbor-codec/try.h>

cbor::Result<User> round_trip(const User& user) {
    CBOR_TRY_ASSIGN(bytes, cbor::encode(user));  // on success, declares bytes and takes the value
    return cbor::decode<User>(bytes);
}
```

| Form | On success | On failure |
| --- | --- | --- |
| `CBOR_TRY(expr)` | Ignores the value and goes on | Returns `cbor::unexpected(r.error())` |
| `CBOR_TRY_ASSIGN(var, expr)` | Declares `var` and gives it the value | Returns `cbor::unexpected(r.error())` |

Without the macros, check the `Result` by hand and propagate `cbor::unexpected(r.error())`. A plain `return r;` works only when the function returns the same type as `r`.

## 3. Decoding

### 3.1 Typed Decoding

```cpp
cbor::Result<User> r = cbor::decode<User>(wire);  // wire is an existing input buffer
if (!r) {
    log(cbor::format_error(r.error()));  // e.g. "missing_field at field(2), offset 12: a required field is missing"
    return;
}
use(*r);
```

The default decoding rules:

- A struct reports `unknown_field` for a key outside its field table; with the field table wrapped in `cbor::allow_unknown_fields(...)`, such keys are skipped instead (see [§5.1](#51-built-in-mappings)). A missing required field is `missing_field`; a declared field that appears twice is `duplicate_field`.
- Integers are checked against the range of the target type: decoding `300` as a `uint8_t` reports `integer_overflow`.
- CBOR types must match exactly: a text string is not taken as a byte string, nor a boolean as an integer. `std::optional<T>` rejects `null` by default; only a field declared `cbor::nullable` accepts it.
- The byte input must hold exactly one complete CBOR item. The whole input is validated once, on entry, which rejects malformed data, invalid UTF-8 text and trailing bytes.
- A `cbor::ByteView` with a null `data()` and a non-zero size is the caller's error: it is reported as `invalid_view` (at offset 0), and nothing is read. The same holds when encoding, for `encode_bytes()`, for a fixed buffer, and for the `std::string_view` given to `encode_text()` (a `std::string_view` member of a struct included).
- An indefinite-length item passes entry validation as long as its structure is valid. Reading it reports `unsupported_indefinite_length`; one that is skipped, never read, does not affect decoding. Map keys need not be sorted.
- `std::bad_alloc` during decoding becomes `out_of_memory`; any other exception a custom Codec throws propagates as it is (see [§5.3](#53-custom-codecs)).
- Decoding a `std::vector<T>` reserves the length its array head declares, but at most 64 KiB of element storage before the items decode; a longer array grows as its items decode. A short input whose items fail therefore costs at most 64 KiB per vector, however many items it declares. Items that do decode can still take more memory than their encoding (an empty text string is 1 byte on the wire but a whole `std::string` in memory, up to `sizeof(T)` bytes per byte of input), so limit the size of the input you accept.
- Nesting depth has a compile-time limit, 256 levels by default (containers and tags each count one level); beyond it, `parse()` reports `nesting_too_deep`. The CMake option `CBOR_CODEC_MAX_NESTING` changes the limit; there is no run-time `max_depth` parameter. Decoding a recursive type (one whose field table refers to itself, directly or indirectly) uses about 2.5–3 KB of stack per level, up to about 0.4 MB at the default limit; lower the limit to decode such types on a thread with a small stack.

### 3.2 The Error Object

`cbor::Error` holds structured error information, and allocates no memory itself:

| Member | Meaning |
| --- | --- |
| `code` | The kind of error, a `cbor::ErrorCode` |
| `offset` | The byte offset in the input of the item in error |
| `expected` / `actual` | The expected and actual `cbor::ItemType`, for `type_mismatch` |
| `path` | Where the item in error sits, from the outermost level in: a `cbor::Path` of up to 16 nodes |

Each node of the path, `path[i]` for `i` below `path.size()`, is a `cbor::PathNode`: an integer key, a text key with its name as the type declares it, an array index, or the key or the value of a map entry, given by the entry's position in the map. Indices and positions count from 0. The path holds no input data: the names come from the types' field tables, and a map entry's key itself is not recorded.

A path deeper than 16 nodes keeps its outermost 8 and its innermost 8: `path.truncated()` is then `true`, and `path.depth()` gives the full number of nodes. This affects only how the error is shown, not the error code, the byte offset or the result of decoding.

`cbor::format_error(err)` turns an error into one line: the code, where the item in error sits, its offset, and what went wrong:

```cpp
log(cbor::format_error(err));
// type_mismatch at field(2)[0].field(3), offset 15: expected an unsigned integer, got a text string
```

- An integer key shows as `field(2)`; a text key as its name, or as `field("...")` when the name has a character other than letters, digits, `_` and `-`, or starts with a digit; an array index as `[0]`; a map entry as `entry(1).key` or `entry(1).value`. C++ member names are not shown: an integer key shows as the number the protocol uses. A text key added by a custom Codec has no name and shows as `text_field(N)`, its position in that Codec's own table.
- An error with no path shows only its offset, as in `type_mismatch at offset 6: ...`. A view accessor's error during manual traversal never has a path, however deep the item: the accessor does not know how the caller got there. A truncated path shows how many nodes were left out between its outer and inner parts, as in `... (3 levels not recorded) ...`.
- An error that has no place in the input (`out_of_memory`, the Encoder's errors, `invalid_view`) shows only the code and what went wrong, as in `buffer_too_small: the fixed buffer is too small`. `invalid_utf8` and `invalid_value` are the exceptions: the Encoder shares them with decoding, so an invalid text, or a value the Encoder cannot encode (an empty `std::optional`, a null `const char*`), shows `... at offset 0: ...`.
- `format_error<T>(err)` gives the same line; it remains for existing code.
- Formatting works only on an existing `Error`, and never parses the input again. What goes into logs is still up to the application's own policy on sensitive data.
- A text-key node refers to the field table of the module (the executable or shared library) that decoded it. Read `path[i]` or call `format_error()` on an `Error`, or on a copy of it, only while that module is loaded. An `Error` holds addresses inside its process: to pass an error to another process, to an enclave's host or to a protocol peer, pass the formatted line, and never read the path of, or format, an `Error` whose bytes came from outside the process.

### 3.3 Manual Traversal with Views

When no C++ object is needed, or the structure is not known in advance, views traverse the data directly:

```cpp
cbor::Result<cbor::ValueView> root = cbor::parse(bytes);  // validates the whole input once
if (!root) return;

auto map = root->as_map();  // Result<MapView>
if (!map) return;

for (auto entry : *map) {  // by value: each entry is a lightweight cursor
    auto key = entry.key.as_uint();
    if (!key) continue;  // skip keys that are not integers
    switch (*key) {
    case 1:
        if (auto id = entry.value.as_uint()) use_id(*id);
        break;
    case 2:
        if (auto name = entry.value.as_text_view()) use_name(*name);  // std::string_view, no copy
        break;
    default:
        break;  // the iterator skips unknown fields
    }
}
```

Rules for accessing views:

- Once `parse()` has succeeded, the data the views point at is fully validated. As long as the lifetime rules are followed, an accessor can fail only on a type mismatch, an integer out of range, or an indefinite-length item it would read (`unsupported_indefinite_length`); `type()`, iteration and `size()` never fail.
- `as_text_view()` / `as_bytes_view()` return views into the input. For a copy that owns its data, use `cbor::decode<std::string>(entry.value)` or `cbor::decode<std::vector<uint8_t>>(entry.value)`.
- Arrays and maps support sequential traversal only; there is no indexed access.
- Iteration steps over whole logical CBOR items: a chain of tags and the value it finally tags form one item, and the iterator stops at the start of the outermost tag.
- Dereferencing an iterator returns a lightweight view by value: write `for (auto item : array)` / `for (auto entry : map)`, not `auto&`. While the underlying input stays valid and unchanged, it can be traversed again. `begin()` and `end()` have the same type, and can be passed directly to standard algorithms that take input iterators, such as `std::find_if(array.begin(), array.end(), pred)`.
- Tags are handled explicitly: `type()` returns the tag type, `tag()` gives the tag number, and `tagged_value()` returns the value with one tag removed.

### 3.4 Lifetime

```cpp
std::vector<uint8_t> wire = receive();
auto root = cbor::parse(wire);  // allowed: the input is an lvalue
// use root and the views derived from it
// while views are in use, wire must stay alive and unchanged

auto bad = cbor::parse(receive());  // compile error: no views over a temporary container
```

Once the input buffer is freed or changed, the views over it, and every view derived from them, are invalid and must not be used again. Objects from typed decoding own their data, and are unaffected when the input buffer is freed.

In a TEE, if the input lies in untrusted memory (such as host memory outside an SGX enclave), copy it into trusted memory before calling `parse()`: rewrites of that memory from outside happen concurrently with the library's reads, are beyond what the library protects against, and can lead to out-of-bounds reads.

Lifetime misuse that compiles is collected in [PITFALLS.md](PITFALLS.md) §1.

## 4. Encoding

Encoding writes straight into the target container, in order. Each call encodes once, including the conversion of business objects such as big integers and curve points: the library does not compute the length in advance, and does not retry when space runs out. When the container grows, only the bytes already produced are moved.

### 4.1 Returning a New Container

```cpp
auto a = cbor::encode(u);  // Result<std::vector<uint8_t>>
auto b = cbor::encode<SecureBytes>(u);  // Result<SecureBytes>
```

The default output container is `std::vector<uint8_t>`. The template parameter `Out` selects another container; see [§4.5](#45-custom-byte-containers) for the requirements. `encode<Out>` default-constructs an `Out`, calls `encode_to()`, and returns it by move, without copying the output bytes again.

### 4.2 Writing into an Existing Container or a Fixed Buffer

```cpp
std::vector<uint8_t> frame = {kMessageTypeUser};
cbor::Result<size_t> n = cbor::encode_to(u, frame);  // appends after the existing bytes
// *n is the number of bytes appended, not frame.size()

uint8_t stack_buf[256];
cbor::Result<size_t> m = cbor::encode_to(u, cbor::MutableByteView(stack_buf));
if (!m && m.error().code == cbor::ErrorCode::buffer_too_small) { /* needs a larger buffer */ }
```

- **Appends.** Content already in a growable container is kept as it is, and the CBOR bytes go after it; the return value is the number of bytes this call appended, not the container's total size.
- **No rollback on failure.** A failed encoding may leave partial output behind, which must not be taken for valid CBOR. To append to the final target only once encoding has succeeded, encode into a temporary container first, then concatenate.
- **Fixed buffers.** A fixed buffer uses TinyCBOR's fixed-buffer mode, and reports `buffer_too_small` when space runs out; on failure, what has been written is just as unusable. A fixed buffer is a writable `sbuf::span` of any length, such as the result of `as_writable_span(SecureArray)`; for a `std::vector`, write `cbor::MutableByteView(v.data(), v.size())`.
- **The value being encoded must not refer to any memory of the output target (the container or fixed buffer); doing so is undefined behavior.** That holds even for a reference taken before encoding began. A common misuse:

  ```cpp
  CBOR_TRY(cbor::encode_to(header, out));
  Envelope env{cbor::ByteView(out.data(), out.size()), payload};  // wrong: env refers to bytes inside out
  CBOR_TRY(cbor::encode_to(env, out));         // undefined behavior: out may move first
  ```

  Encoding a struct writes the array or map head first; once the container grows, the view in `env` points at freed memory. The program may crash, or it may report success with the contents of freed memory mixed into the output. When the library can detect the overlap, it reports `input_overlaps_output` and writes nothing; but detection is only a backstop, and a case like the one above usually goes undetected: no error does not mean no problem. To refer to earlier output, encode into another container first, then concatenate. Testing under AddressSanitizer catches most of what detection misses, unless the container's storage comes from a custom allocator such as a memory pool.

Misuse of the two rules above, no rollback on failure and no references into the output target, is collected in [PITFALLS.md](PITFALLS.md) §3.

### 4.3 Reserving Space

The library neither computes the encoded length in advance nor takes a length hint. `encode()` starts from a new, empty container; a caller who knows the rough length can `reserve()` an existing container, then call `encode_to()`:

```cpp
SecureBytes buf;
buf.reserve(4096);  // reserve the expected size: fewer reallocations and wipes
CBOR_TRY(cbor::encode_to(u, buf));
```

With a wiping allocator, growth adds the cost of moving the data and wiping the old memory; reserving space up front cuts that cost. When a frame format carries a length prefix, encode the CBOR into a temporary container first, and write the frame header once the length is known.

### 4.4 Building CBOR by Hand

To build CBOR item by item, or to write a custom `Codec<T>`, use the `Encoder` directly:

| Operation | Method |
| --- | --- |
| Start a definite-length container | `start_array(n)` / `start_map(n)` |
| Add an array element | `array.add(value)` |
| Add a map key-value pair | `map.entry(key, value)` |
| Close a container, checking the count | `array.end()` / `map.end()` |
| Finish the top level and get the number of bytes written | `enc.finish()` |

#### Basic Use

```cpp
std::vector<uint8_t> out;
cbor::Encoder enc(out);  // writes straight into out, which must outlive enc

auto map = enc.start_map(2);  // Result<MapEncoder>
if (!map) return cbor::unexpected(map.error());

CBOR_TRY(map->entry(1, "alice"));  // key and value in one call
CBOR_TRY(map->entry(2, pubkey));  // pubkey is a std::vector<uint8_t>, encoded as a byte string
CBOR_TRY(map->end());  // closes the map, checking exactly 2 pairs were written

CBOR_TRY_ASSIGN(n, enc.finish());  // checks exactly one top-level item and all containers closed
// n is the number of bytes appended to out
```

Arrays work the same way. This is a separate encoding: an Encoder cannot be used after `finish()`.

```cpp
std::vector<uint8_t> out2;
cbor::Encoder enc2(out2);
auto array = enc2.start_array(2);
if (!array) return cbor::unexpected(array.error());
CBOR_TRY(array->add(123));
CBOR_TRY(array->add("alice"));
CBOR_TRY(array->end());  // [123, "alice"]
CBOR_TRY(enc2.finish());
```

`add()` / `entry()` use the same type mapping as `encode()`. A `std::vector<uint8_t>`, for example, encodes as a byte string and a `std::vector<int>` as an array, so `map->entry(2, values)` writes a nested structure directly. The `Encoder` also provides primitives such as `encode_uint()` / `encode_text()` / `encode_bytes()` / `encode_tag()` for custom Codecs.

#### Errors, Counts and Lifetime

- **Check the `Result` of every step.** See [§2.2](#22-checking-and-propagating-errors). Return as soon as an error occurs: even after the Encoder has stopped writing, the arguments of later calls are still evaluated first, which may still run expensive business conversions. The returned `Result` is marked `[[nodiscard]]`.
- **Sticky failure.** Once an operation returns an error, the Encoder stops writing; later operations return that error, and `end()` / `finish()` do not overwrite it. A custom Codec that throws also leaves the Encoder failed (see [§5.3](#53-custom-codecs) for how exceptions propagate); if no `Result` error had been recorded before, the next call reports `encoder_misuse`.
- **`entry()` neither rolls back nor removes duplicates.** When the key is written and the value fails, the key stays; writing the same key twice produces two pairs, and does not overwrite the first value.
- **Declared counts are checked.** An array counts elements and a map counts key-value pairs. Going beyond the count declared in `start_*()` makes `add()` / `entry()` fail at once; falling short makes `end()` report `too_few_items`.
- **Close explicitly.** `end()` closes a child container, and `finish()` completes the whole encoding. Destructors write nothing, close no containers and assert nothing about unclosed ones, so an early return after an error destroys the objects normally.
- **Keep the output target alive.** The output container must outlive the `Encoder`. An `Encoder` can be neither copied nor moved; a container encoder cannot be copied but can be moved, which leaves the source unusable.

These misuses report `encoder_misuse`:

| Area | Misuse |
| --- | --- |
| Nesting | Writing to or closing the parent container while a child container is open |
| Closing | Writing to a closed child container, or calling `end()` twice |
| Finishing | Calling `finish()` while a container is still open, or when the top level does not hold exactly one item |
| After finishing | Writing more, or calling `finish()` twice |

#### Nested Containers

The root Encoder and the container encoders open containers the same way:

| Object | Start an array | Start a map |
| --- | --- | --- |
| `Encoder` | `start_array(count)` | `start_map(count)` |
| `ArrayEncoder` | `start_array(count)` | `start_map(count)` |
| `MapEncoder` | `start_array(key, count)` | `start_map(key, count)` |

```cpp
// {1: "alice", 2: [100, 200], 3: {"enabled": true}}
std::vector<uint8_t> out;
cbor::Encoder enc(out);

CBOR_TRY_ASSIGN(root, enc.start_map(3));
CBOR_TRY(root.entry(1, "alice"));

CBOR_TRY_ASSIGN(values, root.start_array(2, 2));  // key 2, value a 2-element array
CBOR_TRY(values.add(100));
CBOR_TRY(values.add(200));
CBOR_TRY(values.end());

CBOR_TRY_ASSIGN(options, root.start_map(3, 1));  // key 3, value a map with 1 pair
CBOR_TRY(options.entry("enabled", true));
CBOR_TRY(options.end());

CBOR_TRY(root.end());
CBOR_TRY(enc.finish());
```

- A child container is one item of its parent. A map's `start_*(key, count)` writes a key-value pair, the key encoded by the usual type mapping; the pair counts toward the parent as soon as the child container is created, without waiting for `end()`.
- While a child container is open, writing to or closing its parent reports `encoder_misuse`. With several levels of nesting, call `end()` from the innermost level outward.
- A `MapEncoder`'s `start_array()` / `start_map()` take both a key and a count; there is no overload without the key. A Codec called through `entry()` / `add()` still receives an `Encoder&`, and can build a complete nested value in it; see [§5.3](#53-custom-codecs).
- When a complete C++ object already exists, use `add()` / `entry()` directly. With `values` a `std::vector<int>{100, 200}`, for example, `root.entry(2, values)` gives the same result as the item-by-item construction above. Use the nested API to produce values step by step, or to mix elements of different types.

Nested containers follow the same rules for counts, failure and moves.

### 4.5 Custom Byte Containers

`encode_to()` recognizes the two bulk-append interfaces below at compile time; a container that has both is used through `append()`. No base class, traits specialization or adapter registration is needed, and on success the call returns the number of bytes appended.

```cpp
out.append(data, size);  // (1) append(const uint8_t*, size_t)
out.insert(out.end(), data, data + size);  // (2) insert(end, first, last), the STL interface
```

| Container or interface | Path taken |
| --- | --- |
| `std::vector<uint8_t>` | `insert` |
| `SecureBytes`, that is, `std::vector<uint8_t, SecureAllocator>` | `insert` |
| A custom buffer with `append(const uint8_t*, size_t)` | `append` |
| `std::string`, `SecureString` | Not accepted: the element is `char`, not a byte |
| Both interfaces | `append` |
| Neither interface | Compile error: `Container must support append() or insert()` |

```cpp
// Sketch of a custom container interface; append grows and copies as the container sees fit.
struct MyBytes {
    std::unique_ptr<uint8_t[]> buf;
    size_t size = 0, capacity = 0;
    void append(const uint8_t* data, size_t n) { /* grow and copy the bytes; omitted here */ }
};

MyBytes out;
CBOR_TRY(cbor::encode_to(u, out));
auto fresh = cbor::encode<MyBytes>(u);  // Result<MyBytes>; MyBytes must be default-constructible and movable
```

#### Requirements

- The two paths are detected differently. The `append` path needs a function that takes a `const uint8_t*` and a `size_t`, and no `value_type`; `MyBytes` above takes this path.
- The `insert` path needs a `value_type` of `uint8_t` or `std::byte`: `sizeof(value_type) == 1` is not enough. A `std::byte` container receives a `const std::byte*`; the adapter converts the pointer type.
- `std::string`'s `append(const char*, size_t)` does not meet the byte interface's requirements, so a `std::string` cannot be an output target.
- Beyond the interface of the path taken, nothing is required: no `data()`, `size()`, `resize()` or `reserve()`. A container with only `push_back()`, `write()` or `operator<<` is not recognized. Only growable byte buffers are supported; `std::list<uint8_t>` and the like are not.
- The compile-time detection only confirms that the interface can be called. The container itself must append the bytes at its end, in order, keeping what it already holds.

#### Output Errors

An exception thrown by the append interface is caught by the library's internal writer callback, and never passes through TinyCBOR's C code. Once a write fails, the append interface is not called again, and the error code stays that of the first failure. The errors are:

| Cause | Error code |
| --- | --- |
| The append interface throws `std::bad_alloc` | `out_of_memory` |
| The append interface throws another exception | `output_error` |
| A fixed buffer runs out of space | `buffer_too_small` |
| A fixed buffer has a null `data()` and a non-zero size | `invalid_view` |
| The value being encoded refers to the output target's memory (when detected) | `input_overlaps_output` |

`Error` does not keep the exception's message. The current version provides no output adapters for files, sockets or hash computations, and no interface for registering custom sinks.

## 5. Type Mapping and Custom Codecs

### 5.1 Built-in Mappings

The built-in mapping is decided by the C++ type, and decoding matches the corresponding CBOR type strictly. A `std::vector<uint8_t>`, for example, maps to a byte string, and a `std::vector<uint16_t>` to an array of integers: changing the element type changes the encoding.

The current version provides no `float` / `double` mapping, no floating-point encoding primitives and no floating-point view accessors. A valid floating-point value still passes `parse()`: `type()` identifies its type, and a struct that allows unknown fields skips floating-point values among them, but no built-in mapping decodes one into a C++ floating-point type.

#### Encoding (C++ → CBOR)

| C++ type | CBOR | Initial byte (hex) | Notes |
| --- | --- | --- | --- |
| `bool` | true / false | `f5` / `f4` | Booleans and integers are kept strictly apart |
| `uint8_t` … `uint64_t` and aliases (`size_t` and so on) | unsigned integer | `00`–`1b` | Shortest width for the value |
| `int8_t` … `int64_t` and aliases (`int`, `long` and so on) | unsigned or negative integer | `00`–`1b` / `20`–`3b` | Non-negative values as unsigned |
| `std::string`, `std::string_view`, `const char*`, string literals | text string | `60`–`7b` | UTF-8 checked before encoding; the last three are encode-only |
| `std::vector<uint8_t, Alloc>`, `std::vector<std::byte, Alloc>` | byte string | `40`–`5b` | Any allocator, `SecureBytes` included |
| `ByteView` | byte string | `40`–`5b` | Encode-only; useful in hand-written Codecs |
| `std::array<uint8_t, N>`, `std::array<std::byte, N>` | byte string | `40`–`5b` | Fixed length |
| `std::vector<T>`, `std::array<T, N>` (T not a byte) | array | `80`–`9b` | Definite-length array |
| `std::tuple<Ts...>` | array, by position | `80`–`9b` | In the order of the tuple's elements |
| A struct with `cbor_elements()` | array, by position | `80`–`9b` | Elements in descriptor order; a type with a `cbor::Ignore` member cannot be encoded |
| `std::map<K, V>` | map | `a0`–`bb` | In the order of K; K is any type with a Codec |
| A struct with `cbor_fields()` | map | `a0`–`bb` | In field table order; an optional field without a value is left out by default, and written as `null` when declared `nullable` |

#### Decoding (CBOR → C++)

| CBOR type | Initial byte (hex) | Decodes into | Rules |
| --- | --- | --- | --- |
| unsigned integer | `00`–`1b` | Any integer type | `integer_overflow` outside the target's range |
| negative integer | `20`–`3b` | Signed integer types | A type mismatch for an unsigned type; `integer_overflow` below the minimum of `int64_t` |
| byte string | `40`–`5b` | `std::vector<uint8_t, Alloc>`, `std::vector<std::byte, Alloc>` and the fixed-length byte arrays of the same element types | `length_mismatch` when a `std::array`'s length is not N |
| text string | `60`–`7b` | `std::string` | UTF-8 already checked on entry |
| array | `80`–`9b` | `std::vector<T>`, `std::array<T, N>`, `std::tuple<Ts...>`, a `cbor_elements()` struct | `length_mismatch` when a `std::array` / `tuple` has a different number of elements |
| map | `a0`–`bb` | `std::map<K, V>`, a `cbor_fields()` struct | A duplicate key is `duplicate_key` / `duplicate_field`: neither the first value is kept nor the old one overwritten. A struct's unknown field is `unknown_field` by default, and skipped when unknown fields are allowed |
| Any valid item | Any valid initial byte | `cbor::Ignore` | Skips one whole logical item, tag chain included; no copy, no allocation; decode-only |
| true / false | `f4` / `f5` | `bool` | Booleans and integers are kept strictly apart |
| null | `f6` | An optional field or element declared `cbor::nullable` | A type mismatch without the declaration |
| undefined | `f7` | None | Type mismatch |
| half / float / double | `f9` / `fa` / `fb` | None | Not supported in the current version; type mismatch |
| tag | `c0`–`db` | No built-in target | A custom `Codec` handles it with `tag()` / `tagged_value()`; see [§5.3](#53-custom-codecs) |
| Other simple values | `e0`–`f8` | None | Type mismatch |
| Any indefinite-length item | `5f` / `7f` / `9f` / `bf` | None | Passes entry validation when its structure is valid; reading it reports `unsupported_indefinite_length`, skipping it does not |

The type mismatch rules in the table are for the ordinary built-in conversions. `cbor::Ignore` only skips items, and a custom Codec reads the data by its own contract.

#### Types Without a Built-in Mapping

- `char`, `std::vector<char>`, `wchar_t`: neither text nor bytes, so a compile error. Use `std::string` for text, and `uint8_t` / `std::byte` for bytes.
- Enums: define a Codec explicitly, and check that the value is valid; see [§5.4](#54-external-types-and-field-level-codec-overrides).
- `std::unordered_map`: its iteration order is not guaranteed, which breaks the requirement that typed encoding give stable, repeatable output.
- `std::list`, `std::deque`, `std::set`, `std::variant`, smart pointers: not supported in the current version; to be considered later as needs arise.
- `std::string_view`, `ByteView`, `const char*`, string literals: encode-only; they cannot be targets of typed decoding.

What absence and `null` mean for a `std::optional<T>` depends on where it sits and on its descriptor's metadata; see [§5.2](#52-optional-and-nullable).

#### Field Tables (Maps)

- `cbor::field<1>(&T::m)` declares an integer key; `cbor::field("name", &T::m)` a text key. A field table uses only one kind of key: mixing them is a compile error, and so is the same key appearing twice.
- Encoding writes the fields in field table order. When decoding, a key outside the field table is `unknown_field` by default, and a declared field that appears twice is `duplicate_field`.
- For a type that must accept fields it does not declare (an external format that evolves, a rolling upgrade of your own protocol), wrap the field table in `cbor::allow_unknown_fields(std::make_tuple(...))`: unknown fields are then skipped. This applies to that type only; a derived type that forwards the base's field table keeps it; `cbor_elements()` cannot allow unknown fields.
- To accept a few known fields without reading them, declare each with a `cbor::Ignore` member, which is more precise than allowing every unknown field. Such a member is a required field by default; for one that may be absent, write `std::optional<cbor::Ignore>`. A type with an `Ignore` member is decode-only.
- Text keys are compared byte by byte, with no UTF-8 normalization.
- For a COSE / CWT map that mixes integer and text labels, decode its integer-keyed fields with an integer field table that allows unknown fields; the text-keyed entries are skipped as unknown fields.

#### Element Tables (Arrays)

`cbor_elements()` describes members by position, with `cbor::element(&T::m[, metadata])`:

```cpp
struct Pair {
    uint64_t id;
    std::string name;

    static constexpr auto cbor_elements() {
        return std::make_tuple(
            cbor::element(&Pair::id),
            cbor::element(&Pair::name));
    }
};
// Pair{42, "alice"} encodes as [42, "alice"].
```

- Element descriptors take the same metadata as `field()`: a Codec override and `cbor::nullable`.
- A struct defines either `cbor_fields()` or `cbor_elements()`; defining both is a compile error.
- Decoding first checks that the array's length equals the number of descriptors. If it does not, decoding reports `length_mismatch` before decoding any element; if it does, the elements are decoded in order.
- A positional array cannot leave out elements. For optional elements, see [§5.2](#52-optional-and-nullable).
- `cbor::Ignore` takes up one position, and decoding skips the logical item there. A type with an `Ignore` member is decode-only: trying to encode it is a compile error that names the member, and nested types follow the same rule.
- `std::tuple<Ts...>` also maps to an array by position, with no member-pointer descriptors.

Typed decoding of a struct with either kind of table default-constructs it and then assigns the members one by one, so the struct must be default-constructible; so must the element types of a `std::array<T, N>` of non-byte elements and of a `std::tuple`. A type that cannot be default-constructed can specialize `Codec<T>` and construct itself. The same member appearing twice in a table is a compile error.

Tables are not inherited: a derived type must declare its own `cbor_fields()` or `cbor_elements()`, or it does not compile, so that encoding never silently drops the members the derived type adds. For a mere alias, use `using AdminUser = User;`; for a distinct type that keeps the base's table, forward it in one line:

```cpp
struct AdminUser : User {
    static constexpr auto cbor_fields() { return User::cbor_fields(); }
};
```

A forwarded table keeps any `cbor::allow_unknown_fields` on the base's field table. The check goes by the class the table's member pointers belong to, so two cases escape it: an empty table, and the table of an intermediate class that lists only members of its own base. Watch for these yourself.

### 5.2 optional and nullable

`std::optional<T>` says that a map field may be absent; `cbor::nullable` further allows a field or element to be explicitly `null`. The two mean different things and are declared separately:

```cpp
struct Msg {
    std::optional<std::vector<uint8_t>> nonce;

    static constexpr auto cbor_fields() {
        return std::make_tuple(
            cbor::field<1>(&Msg::nonce, cbor::nullable));  // explicit null allowed
    }
};
```

Map fields behave as follows; a field with a value is encoded and decoded as a `T` either way:

| Field declaration | Decoding: field absent | Decoding: field is `null` | Encoding: optional without a value |
| --- | --- | --- | --- |
| `std::optional<T>` | `std::nullopt` | Type mismatch | Field left out |
| `std::optional<T>` + `cbor::nullable` | `std::nullopt` | `std::nullopt` | Key written with `null` |

Elsewhere:

- An array element or a top-level optional value cannot be "absent": with a value, it is encoded as a `T`; without one, encoding reports `invalid_value`. Decoding decodes a `T` and wraps it in an optional.
- An optional array element declared `cbor::nullable` through `element()` is encoded as `null` when it has no value, and `null` decodes to `std::nullopt`.
- `cbor::nullable` is for `field()` / `element()` descriptors only, not for top-level values or the elements of ordinary containers.

### 5.3 Custom Codecs

When a type needs an encoding of its own, specialize `Codec<T>`. This one encodes a timestamp as CBOR tag 1 and an integer:

```cpp
struct Timestamp { int64_t epoch_seconds; };

template <>
struct cbor::Codec<Timestamp> {
    static cbor::Result<void> encode(cbor::Encoder& enc, const Timestamp& t) {
        if (auto r = enc.encode_tag(1); !r) return r;  // the tag and the integer after it form one item
        return enc.encode_int(t.epoch_seconds);
    }

    static cbor::Result<Timestamp> decode(cbor::ValueView v) {
        auto tag = v.tag();
        if (!tag) return cbor::unexpected(tag.error());
        if (*tag != 1) {
            return cbor::unexpected(cbor::Error{
                cbor::ErrorCode::type_mismatch, v.offset()});
        }
        auto inner = v.tagged_value();
        if (!inner) return cbor::unexpected(inner.error());
        auto secs = inner->as_int();
        if (!secs) return cbor::unexpected(secs.error());
        return Timestamp{*secs};
    }
};
```

`Timestamp` can then be a field or a `vector` element, or be passed directly to `encode()` / `decode<Timestamp>()`.

#### The Encoding Contract

`Codec::encode()` must produce **exactly one complete logical CBOR item**. The `Encoder&` it receives is the encoding context of the current item: at the top level, in an array or in a map, a Codec uses the same interface.

A tag chain and the value it tags form one item: in the example, `encode_tag(1)` and `encode_int()` together make one item. `add()` / `entry()` check how many items a Codec wrote, and `finish()` checks the top level; writing no item, or more than one, is `encoder_misuse`.

#### Errors and Exceptions

A Codec should check for expected data problems itself, such as a value that cannot be represented or an invalid curve point, and return them as `Result` errors. Exceptions are handled by where they come from:

| Source | Handling |
| --- | --- |
| A Codec returns an expected data error | Propagates through `Result` |
| `std::bad_alloc` in `encode()` / `encode_to()` / `decode<T>()`, one thrown by a user Codec included | The public entry point maps it to `out_of_memory` |
| Any other exception thrown by a user Codec | Propagates as it is; when encoding, the Encoder is failed and the output unusable |
| An exception thrown by the output container's append interface | Turned into an error by the writer callback; see [§4.5](#45-custom-byte-containers) |

Calling the Encoder directly comes without the public entry points' guarantee of catching `std::bad_alloc`.

To create an error, use `return cbor::unexpected(cbor::Error{code, offset});`; for propagating an existing one, see [§2.2](#22-checking-and-propagating-errors).

### 5.4 External Types and Field-Level Codec Overrides

Types such as big integers, curve points, hashes and enums plug in through `encode()` / `decode()` as well. A Codec can be specialized as a type's default representation, or a field or element descriptor can override the default, without any change to the external type.

#### Defining a Codec

Take a big integer type from crypto-suites and a business enum as examples:

```cpp
using safeheron::sbuf::SecureBytes;
using safeheron::sbuf::make_secure_bytes;

// BN encodes as a 32-byte big-endian byte string; the temporary encoding lives in SecureBytes,
// whose allocator wipes the memory when it is released.
struct Bn32BE {
    static cbor::Result<void> encode(cbor::Encoder& enc, const BN& v) {
        if (v.ByteLength() > 32) {
            return cbor::unexpected(cbor::Error{cbor::ErrorCode::invalid_value});
        }
        SecureBytes buf = make_secure_bytes<32>();
        v.ToBytes32BE(buf.data(), 32);
        return enc.encode_bytes(buf);  // a SecureBytes goes straight in
    }
    static cbor::Result<BN> decode(cbor::ValueView v) {
        auto bytes = v.as_bytes_view();
        if (!bytes) return cbor::unexpected(bytes.error());
        if (bytes->size() != 32) {
            return cbor::unexpected(cbor::Error{
                cbor::ErrorCode::length_mismatch, v.offset()});
        }
        return BN::FromBytesBE(bytes->data(), 32);  // reads the view directly, no intermediate byte copy
    }
};

enum class MessageType {
    keygen_round1,
    keygen_round2
};

// The enum encodes as an agreed integer; decoding accepts known values only.
// An unknown value is a data error.
struct MessageTypeCodec {
    static cbor::Result<void> encode(cbor::Encoder& enc, MessageType t) {
        switch (t) {
        case MessageType::keygen_round1: return enc.encode_uint(1);
        case MessageType::keygen_round2: return enc.encode_uint(2);
        default:
            return cbor::unexpected(cbor::Error{cbor::ErrorCode::invalid_value});
        }
    }
    static cbor::Result<MessageType> decode(cbor::ValueView v) {
        auto n = v.as_uint();
        if (!n) return cbor::unexpected(n.error());
        switch (*n) {
        case 1: return MessageType::keygen_round1;
        case 2: return MessageType::keygen_round2;
        default:
            return cbor::unexpected(cbor::Error{
                cbor::ErrorCode::invalid_value, v.offset()});
        }
    }
};
```

When writing a Codec for data that is hashed or signed, be clear about these constraints:

- **Restrict the representation of business values.** `Bn32BE` accepts 32 bytes only, and `PointCodec` only the point formats it declares. That alone does not make the CBOR bytes unique: rejecting integers or length heads that are not in their shortest form is an extra constraint; see [Appendix A](#appendix-a-candidates-for-later-versions).
- **Give the temporary storage of sensitive data a clear boundary.** In the example, the temporary buffer for the BN encoding is a `SecureBytes`, wiped when its lifetime ends; decoding reads from the input view, without another explicit copy of the bytes. The example does not mean that the cryptographic library's internals, or the caller's input buffer, make no other copies.

#### The Curve Point Example

`CurvePoint` encodes as a three-element array `[1, crv, bytes]`: a format version, a COSE curve number and the point's bytes. The default `Codec<CurvePoint>` uses the compressed encoding for short Weierstrass curves such as secp256k1 and P-256; the field-level override `UncompressedPoint{}` uses the uncompressed one. Both share `PointCodec<bool Compressed>`, whose decoding rejects an unknown version, an unknown curve, a wrong length and an invalid point.

This encoding is implemented and maintained by crypto-suites; cbor-codec-cpp depends neither on that project nor on its types. The curve numbers are those of the IANA COSE Elliptic Curves registry, with a private-use number for a curve the registry lacks: the array reuses COSE's curve numbers, but is not a COSE_Key. `BN`, `CurvePoint`, `UncompressedPoint` and the default curve point Codec used below all come from the downstream project.

#### Overriding a Field's Codec

A Codec is chosen in this order: an explicit override on the field or element, then the type's default `Codec<T>`. With neither, compilation fails.

- An override Codec's `encode()` takes a `T`, and its `decode()` returns a `Result<T>`.
- For a `std::optional<T>`, the library handles having a value, having none and `null`; the override Codec handles only the `T` inside.
- The arguments after the member pointer in `field()` are a metadata list, in any order, with at most one Codec override and one `cbor::nullable`; both can be given together.

```cpp
struct KeyShare {
    uint64_t    index;
    BN          share;  // field-level override: 32-byte big-endian
    CurvePoint  pub;  // default Codec<CurvePoint>: compressed point
    CurvePoint  nonce_point;  // field-level override: uncompressed point
    std::optional<std::vector<uint8_t>> aux;

    static constexpr auto cbor_fields() {
        return std::make_tuple(
            cbor::field<1>(&KeyShare::index),
            cbor::field<2>(&KeyShare::share, Bn32BE{}),
            cbor::field<3>(&KeyShare::pub),
            cbor::field<4>(&KeyShare::nonce_point, UncompressedPoint{}),
            cbor::field<5>(&KeyShare::aux, cbor::nullable));
    }
};

// reuse an existing Codec as the type's default Codec
template <> struct cbor::Codec<MessageType> : MessageTypeCodec {};
```

## 6. Working with secure-buffer-cpp

cbor-codec-cpp depends on secure-buffer-cpp: the byte views `ByteView` / `MutableByteView` are its `sbuf::span`. Secure memory containers such as `SecureBytes` plug in through the general container interfaces, with no special adaptation. What each project does:

| Project | Responsibility |
| --- | --- |
| cbor-codec-cpp | The CBOR API, the general output container interface and the built-in type mappings |
| secure-buffer-cpp | Secure memory containers, the wiping allocator and the byte view `sbuf::span` |
| crypto-suites | Depends on both, and defines the Codecs of cryptographic types |
| MPC protocol projects | Define their messages' `cbor_fields()` / `cbor_elements()` |

`SecureBytes` can be the encoding target, the decoding input or a field of a message. These three uses decide which kind of memory holds the output bytes, the input bytes and the decoded field, respectively; no dedicated integration layer or adapter is needed.

### 6.1 As the Encoding Target

When a message holds secrets, its encoding can be kept in a container that is wiped on destruction:

```cpp
using safeheron::sbuf::SecureBytes;

auto out = cbor::encode<SecureBytes>(msg);  // Result<SecureBytes>

SecureBytes frame;
CBOR_TRY(cbor::encode_to(msg, frame));  // appends to an existing SecureBytes
```

`SecureBytes` is a `std::vector<uint8_t, SecureAllocator>`; as an output container, it takes the `insert` path of [§4.5](#45-custom-byte-containers).

### 6.2 As Decoding Input

When the input bytes are already in a `SecureBytes`, pass it directly:

```cpp
SecureBytes wire = receive_secure();

auto root = cbor::parse(wire);  // views refer to wire; no copy
if (!root) return cbor::unexpected(root.error());
auto msg = cbor::decode<Msg>(wire);  // decode takes the container as is
if (!msg) return cbor::unexpected(msg.error());
```

`wire` must stay alive and unchanged while any view derived from it is in use; on destruction its memory is wiped, and the views become invalid. The result of `decode<Msg>()` owns its data, and the kind of memory each of its fields uses is decided by the definition of `Msg`.

### 6.3 As Secret Fields in a Message

Declare a message's secret field as `SecureBytes`, and decoding puts that field in memory from the wiping allocator:

```cpp
struct SecretShare {
    uint64_t    index;
    SecureBytes share;  // decoded into memory from SecureAllocator

    static constexpr auto cbor_fields() {
        return std::make_tuple(
            cbor::field<1>(&SecretShare::index),
            cbor::field<2>(&SecretShare::share));
    }
};

auto ks = cbor::decode<SecretShare>(wire);  // ks->share wipes its memory on destruction
if (!ks) return cbor::unexpected(ks.error());
auto bytes = cbor::encode<SecureBytes>(*ks);  // the output container uses SecureAllocator too
if (!bytes) return cbor::unexpected(bytes.error());
```

The built-in Codec of `std::vector<uint8_t, Alloc>` supports any allocator, so `SecureBytes` and `std::vector<uint8_t>` both map to a byte string; the C++ type of the field decides which allocator decoding uses.

### 6.4 Text Secrets and SecureString

The elements of a `SecureString` are `char`, so it does not convert implicitly to a `ByteView`. To encode it as a text string, take its text view explicitly with `view()`:

```cpp
using safeheron::sbuf::SecureString;

SecureString mnemonic = receive_mnemonic();
CBOR_TRY(enc.encode_text(mnemonic.view()));  // takes the text view explicitly
```

To encode its content as a byte string instead, construct a byte view explicitly.

`SecureString` has no built-in mapping. For round trips as a field, crypto-suites or the application defines `Codec<SecureString>`: encoding uses `view()` and `encode_text()`, and decoding constructs the secure string from `as_text_view()`. cbor-codec-cpp uses only secure-buffer's `sbuf::span`, and does not include `SecureString`'s header for this.

`Error` holds no input bytes; when logging an error, still keep secret content out of the log.

### 6.5 Interoperating with SecureArray and as_span

```cpp
using safeheron::sbuf::SecureArray;

SecureArray<uint8_t, 32> seed = load_seed();
CBOR_TRY(enc.encode_bytes(as_span(seed)));               // a fixed-length span is taken as is
SecureArray<uint8_t, 64> frame;
CBOR_TRY(cbor::encode_to(msg, as_writable_span(frame))); // a fixed buffer of fixed length

auto field = root->as_bytes_view();                      // a ByteView: an sbuf::span, as is
if (!field) return cbor::unexpected(field.error());
bool same = safeheron::sbuf::constant_time_equal(*field, as_span(expected));
```

The views are `sbuf::span`, passed between the two libraries as they are. secure-buffer's byte functions are not found by ADL: call them by their fully qualified names.

## 7. Worked Example: AWS Nitro Attestation Document

The outer layer of an AWS Nitro attestation document is a COSE_Sign1, a four-element array `[protected, unprotected, payload, signature]`. The `payload` holds a text-keyed map, whose `pcrs` is in turn an integer-keyed map. The example brings together a positional array, both kinds of map keys, byte strings, optional fields and the encoding of a signature input.

> **Scope of the example:** the flow below shows how the serialization APIs combine. Certificate chain validation, ES384 signature verification and the PCR policy come from the application; for what the example leaves out, see [§7.3](#73-what-the-example-leaves-out).

### 7.1 Defining the Structures

```cpp
// COSE_Sign1 = [protected: bstr, unprotected: map, payload: bstr, signature: bstr]
struct CoseSign1 {
    std::vector<uint8_t> protected_header;
    cbor::Ignore         unprotected;  // skipped on decode, so CoseSign1 can only be decoded
    std::vector<uint8_t> payload;
    std::vector<uint8_t> signature;

    static constexpr auto cbor_elements() {  // by position, exactly 4 elements
        return std::make_tuple(
            cbor::element(&CoseSign1::protected_header),
            cbor::element(&CoseSign1::unprotected),
            cbor::element(&CoseSign1::payload),
            cbor::element(&CoseSign1::signature));
    }
};

// protected header = {1: alg}, a CBOR map inside the protected byte string.
struct CoseProtected {
    int64_t alg;  // -35 = ES384
    static constexpr auto cbor_fields() {
        return cbor::allow_unknown_fields(std::make_tuple(cbor::field<1>(&CoseProtected::alg)));
    }
};

struct AttestationDocument {
    std::string module_id;
    uint64_t timestamp;  // milliseconds
    std::string digest;  // "SHA384"
    std::map<uint8_t, std::array<uint8_t, 48>> pcrs;
    std::vector<uint8_t> certificate;  // DER
    std::vector<std::vector<uint8_t>> cabundle;  // DER certificate chain
    std::optional<std::vector<uint8_t>> public_key;
    std::optional<std::vector<uint8_t>> user_data;
    std::optional<std::vector<uint8_t>> nonce;

    static constexpr auto cbor_fields() {
        return cbor::allow_unknown_fields(std::make_tuple(
            cbor::field("module_id",   &AttestationDocument::module_id),
            cbor::field("timestamp",   &AttestationDocument::timestamp),
            cbor::field("digest",      &AttestationDocument::digest),
            cbor::field("pcrs",        &AttestationDocument::pcrs),
            cbor::field("certificate", &AttestationDocument::certificate),
            cbor::field("cabundle",    &AttestationDocument::cabundle),
            cbor::field("public_key",  &AttestationDocument::public_key),
            cbor::field("user_data",   &AttestationDocument::user_data),
            cbor::field("nonce",       &AttestationDocument::nonce)));
    }
};

// Sig_structure = ["Signature1", protected, external_aad, payload]
struct SigStructure {
    std::string          context = "Signature1";
    std::vector<uint8_t> protected_header;
    std::vector<uint8_t> external_aad;  // empty byte string for Nitro
    std::vector<uint8_t> payload;

    static constexpr auto cbor_elements() {
        return std::make_tuple(
            cbor::element(&SigStructure::context),
            cbor::element(&SigStructure::protected_header),
            cbor::element(&SigStructure::external_aad),
            cbor::element(&SigStructure::payload));
    }
};
```

The field tables of `CoseProtected` and `AttestationDocument` are wrapped in `cbor::allow_unknown_fields(...)`: a COSE header may carry other labels, and AWS may add fields to the attestation document, so for these two external formats the types must skip keys they do not declare. `CoseSign1` and `SigStructure` are positional arrays, matched strictly by length.

### 7.2 Decoding and Building the Signature Input

`verify_chain()`, `verify_es384()` and `check_pcrs()` are functions the application provides. The function below uses `Result` to keep CBOR encoding and decoding errors apart from the outcome of verification: `false` means verification failed, and `true` that the checks of this example passed. The parameters are `ByteView`s: when the caller's bytes are in a container, pass `cbor::ByteView(v.data(), v.size())` (a view is not constructed implicitly from a container; see [§1](#1-choosing-an-api)).

```cpp
cbor::Result<bool> verify_attestation(cbor::ByteView document_bytes,
                                     cbor::ByteView expected_nonce,
                                     cbor::ByteView nitro_root_ca_der) {
    // 1. Decode COSE_Sign1; this example accepts no tag or a single tag 18.
    auto root = cbor::parse(document_bytes);
    if (!root) return cbor::unexpected(root.error());
    cbor::ValueView cose_view = *root;
    if (cose_view.type() == cbor::ItemType::tag) {
        auto tag = cose_view.tag();
        if (!tag) return cbor::unexpected(tag.error());
        if (*tag != 18) return false;  // any other tag is rejected
        auto inner = cose_view.tagged_value();
        if (!inner) return cbor::unexpected(inner.error());
        cose_view = *inner;
    }
    auto cose = cbor::decode<CoseSign1>(cose_view);
    if (!cose) return cbor::unexpected(cose.error());

    // 2. Decode {1: alg} from the protected byte string, pinning the signature algorithm.
    auto hdr = cbor::decode<CoseProtected>(cose->protected_header);
    if (!hdr) return cbor::unexpected(hdr.error());
    if (hdr->alg != -35) return false;  // ES384 only

    // 3. Decode the payload, keeping its original bytes for the Sig_structure in step 5.
    auto doc = cbor::decode<AttestationDocument>(cose->payload);
    if (!doc) return cbor::unexpected(doc.error());

    // 4. Check that the certificate chain leads to the pinned Nitro root CA, with validity and key usage.
    //    verify_chain is provided by the application.
    if (!verify_chain(doc->certificate, doc->cabundle, nitro_root_ca_der)) return false;

    // 5. Build Sig_structure from the original protected and payload bytes.
    //    The decoded payload is not re-encoded, so the signed input cannot change.
    SigStructure sig_input{"Signature1", cose->protected_header, {}, cose->payload};
    auto to_be_signed = cbor::encode(sig_input);  // Result<std::vector<uint8_t>>
    if (!to_be_signed) return cbor::unexpected(to_be_signed.error());
    if (!verify_es384(doc->certificate, *to_be_signed, cose->signature)) return false;

    // 6. Check the nonce and the PCRs. expected_nonce is freshly generated by the caller for this request.
    //    The nonce here is public; the four-iterator std::equal compares both length and content.
    if (!doc->nonce ||
        !std::equal(doc->nonce->begin(), doc->nonce->end(),
                    expected_nonce.begin(), expected_nonce.end())) {
        return false;
    }
    return check_pcrs(doc->pcrs);
}
```

The example decodes the outer COSE positional array, the integer-keyed map of the protected header and the text-keyed map of the payload, each on its own. The signature input is built from the protected and payload bytes as they were received, and only the `Sig_structure` is encoded, so that re-encoding cannot change what the signature covers.

### 7.3 What the Example Leaves Out

The example does not cover all of what Nitro verification requires:

- `cbor::Ignore` skips one logical item only; it does not check that `unprotected` really is a map.
- COSE header constraints, certificate extensions, the PCR policy, the timestamp and freshness need further checks at the protocol level.
- Accepting tags, handling optional fields and building the signature input should follow the conventions of the protocol actually used.

## 8. Limits

### 8.1 What the Current Version Does Not Provide

- Indefinite-length CBOR encoding, and reading indefinite-length items. The Encoder declares every container's count when it starts it; a valid indefinite-length item passes entry validation, and only reading it fails (§3.1).
- General canonical or deterministic encoding. Typed encoding gives stable output by its own rules, which is not RFC 8949 deterministic encoding (§8.2).
- A DOM object tree. CBOR decodes straight into C++ types, or is read through views, with no generic tree in between.
- CDDL compilation and code generation. A struct describes itself with a compile-time field or element table.
- Conversion to and from JSON. Text strings, byte strings, integer keys and tags keep their CBOR meaning.
- Object graph serialization. Pointers, shared ownership, cycles and polymorphic objects are out of scope: the library maps a C++ value to a CBOR value.

### 8.2 Stable Output and Deterministic Encoding

Stable output, RFC deterministic encoding and the requirements of a signature protocol are three different constraints:

- **Stable output.** The same mapping, value and library version give the same encoded bytes. A struct is written in field table order, a `std::map` in key order, and integers in their shortest width; custom Codecs must give stable output too.
- **RFC 8949 deterministic encoding.** The library does not promise these rules. Map keys are not sorted by their encoded bytes, and the order of C++ keys usually differs from what the RFC requires.
- **Signature protocol requirements.** A protocol that needs re-encoding to give the same bytes must pin the mapping, the encoding rules and the library version, and cannot assume that another CBOR implementation produces the same bytes. Where the protocol allows it, verify the signature against the signed bytes as received.

### 8.3 Sharing a Program with Other CBOR Libraries

The TinyCBOR inside this library is a renamed private copy: every name carries a prefix such as `sfh_cbor_`. So the library can be linked into one program with libcbor or the original TinyCBOR, and their headers can be included together in one source file.

- `<cbor-codec/tinycbor/cbor.h>` is the library's internal header: do not use it directly. If you need TinyCBOR's API, bring a copy of your own.
- A program can hold only one version of this library.

### 8.4 Versions

The version is written once, as three numbers in `<cbor-codec/version.h>`: `CBOR_CODEC_VERSION_MAJOR`, `CBOR_CODEC_VERSION_MINOR` and `CBOR_CODEC_VERSION_PATCH`. `CBOR_CODEC_VERSION_STRING`, such as `"0.3.0"`, is made from them.

- The macros give the version of the headers a translation unit is compiled with; `cbor::version()` returns the version of the library linked in. The two differ only when headers and library come from different versions:

  ```cpp
  if (std::strcmp(cbor::version(), CBOR_CODEC_VERSION_STRING) != 0) {
      // the headers and the library linked in do not match
  }
  ```

- To compile code for more than one version, compare the major and minor numbers together:

  ```cpp
  #if CBOR_CODEC_VERSION_MAJOR > 0 || \
      (CBOR_CODEC_VERSION_MAJOR == 0 && CBOR_CODEC_VERSION_MINOR >= 2)
  // code for 0.2 and later
  #endif
  ```

- Before 1.0, a minor release may break the API, so an installed package satisfies requests for its own minor version only. Request it down to the minor version: `find_package(cbor-codec 0.3 REQUIRED)`.
- Every Safeheron library names its version function `version()`, in its own namespace. With both `using namespace safeheron::cbor;` and `using namespace safeheron::sbuf;` in effect, an unqualified `version()` is ambiguous: write `cbor::version()` or `sbuf::version()`.

## Appendix A: Candidates for Later Versions

These are not part of the API yet, and will be considered only when a real need arises:

| Candidate | Needed for | To be worked out |
| --- | --- | --- |
| `cbor::RawItem` and a view's `raw()` | Forwarding, keeping or writing back a received CBOR substructure as it is | Access to the raw bytes, counting items when writing them back, and whether transcoding is needed |
| A view query for whether an item is in its shortest form | Downstream protocols that require the CBOR to be unique at the byte level | Checking that integers and length heads are in their shortest form; the existing `as_int()` / `as_bytes_view()` do not expose the raw heads |
| An error path on the encoding side | Knowing which field an encoding failure came from | In the current version, `Error.path` is empty on the encoding side; the Encoder would need to keep the path of the current write position, and copy it into the error on the first failure |

Valid CBOR is not the same as a unique byte representation: an integer such as `1` can also be encoded in a longer form, which decoders accept. A standalone encoding such as the curve point of [§5.4](#54-external-types-and-field-level-codec-overrides) needs the shortest-form query above if its protocol requires byte-level uniqueness.
