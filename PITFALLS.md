# Common Misuse: Wrong Code That Compiles

The library stops as much misuse as it can at compile time, with a hint at the fix. The code below compiles, without a warning from GCC or Clang under `-Wall -Wextra`, and the library cannot catch it at run time, or catches only part of it; the result is mostly a dangling view, an out-of-bounds access or undefined behavior. Check against these entries when writing and reviewing code.

Each entry gives the wrong code, what goes wrong, and the right code. As in [USAGE](USAGE.md), `read_file()`, `receive()`, `use()` and the like stand for the application's own logic, and `namespace cbor = safeheron::cbor;` is assumed. All the wrong code is in `tests/test_pitfalls.cpp`, compiled but never run: should an entry stop compiling, the build fails, as a reminder to update this document.

## 1. Lifetime

Views (`ByteView`, `ValueView`, and what `as_bytes_view()` and `as_text_view()` return) do not own their data; they point at memory held elsewhere.

### 1.1 Calling `parse()` with a braced temporary array

```cpp
auto root = cbor::parse({{0x18, 0x2a}});  // the array dies at the ';'
```

`root` and every view derived from it dangle at once: the braces initialize `parse()`'s `ByteView` parameter directly from a temporary array, which `parse()`'s refusal of temporary containers does not cover. Define the array as a variable first:

```cpp
const uint8_t bytes[] = {0x18, 0x2a};
auto root = cbor::parse(bytes);
```

### 1.2 Using views after the input buffer is freed or changed

```cpp
cbor::ByteView sig;
{
    std::vector<uint8_t> wire = receive();
    auto root = cbor::parse(wire);
    if (root) sig = root->as_bytes_view().value_or(cbor::ByteView());
}                                 // wire is freed here
use(sig);                         // reads freed memory
```

Every view points into the input buffer, and all of them become invalid once the input is freed or changed. When it is changed, an accessor sometimes reports `malformed`, but that is not guaranteed. To keep data beyond the input, copy it out (`std::vector<uint8_t>(sig.begin(), sig.end())`), or use `decode<T>` to get an object that owns its data. See [USAGE §3.4](USAGE.md#34-lifetime).

### 1.3 Constructing a view from a braced list

```cpp
cbor::ByteView v({0x18, 0x2a});   // the braced array dies at the ';'
auto root = cbor::parse(v);       // reads freed memory
```

`sbuf::span` can be constructed from a braced list: the compiler creates a temporary array, which is destroyed at the end of the statement. secure-buffer's USAGE lists this one too. Define the array as a variable first: `const uint8_t bytes[] = {0x18, 0x2a}; cbor::ByteView v(bytes);`

### 1.4 Keeping a view of a temporary `std::array` or C array

```cpp
std::array<uint8_t, 32> digest(cbor::ByteView bytes);   // returns by value
cbor::ByteView d = digest(body);    // dangles from the next line on
env.payload = digest(body);         // a ByteView field: dangles before env is encoded
```

`sbuf::span`'s constructors take a `const std::array&` and a reference to an array, and a temporary binds to them too: the temporary array is destroyed at the end of the statement, and the view dangles from then on. Cryptographic code often returns fixed-size arrays (digests, keys) by value. Containers such as `std::vector` do not have this problem: a view cannot be constructed from a container, so such code does not compile. Store the array in a named variable first:

```cpp
const auto d = digest(body);
env.payload = d;                    // d must outlive every use of env
```

## 2. Pointer and Length

### 2.1 A length beyond the actual buffer

```cpp
uint8_t buf[16] = {};
auto root = cbor::parse(cbor::ByteView(buf, 32));               // reads past buf
auto n = cbor::encode_to(msg, cbor::MutableByteView(buf, 32));  // writes past buf
```

Out-of-bounds reads and writes. The library can detect only a null pointer with a non-zero length (reported as `invalid_view`); a length that does not match the pointer goes unnoticed. With an array or a container at hand, let the view take the length itself:

```cpp
auto root = cbor::parse(buf);                                // or cbor::ByteView(buf)
auto n = cbor::encode_to(msg, cbor::MutableByteView(buf));
```

Use a pointer and a length only where they really are all you have.

## 3. Encoding

### 3.1 A value to encode refers to the output buffer

```cpp
CBOR_TRY(cbor::encode_to(header, out));
Envelope env{cbor::ByteView(out.data(), out.size()), payload};  // env refers to bytes inside out
CBOR_TRY(cbor::encode_to(env, out));         // undefined behavior: out may move first
```

Undefined behavior. The library does its best to detect it (`input_overlaps_output`), but `out` may already have grown while an array or map head was written, leaving the view pointing at freed storage, and that usually goes unnoticed. Encode into another container first, then concatenate; see [USAGE §4.2](USAGE.md#42-writing-into-an-existing-container-or-a-fixed-buffer).

### 3.2 Ignoring a failure and using what was written

```cpp
std::vector<uint8_t> out;
(void)cbor::encode_to(msg, out);  // the failure is thrown away
send(out);                        // may hold half an item: not valid CBOR
```

`encode_to` does not roll back on failure, so `out` may be left holding part of an item. The return value is `[[nodiscard]]`, so dropping it gives a warning, but a `(void)` cast, or an assignment that is never checked, gets around that. Check the result, and on failure remove what this call appended:

```cpp
const std::size_t before = out.size();
if (auto n = cbor::encode_to(msg, out); !n) {
    out.resize(before);           // drop the partial item
    return cbor::unexpected(n.error());
}
```

### 3.3 Writing a key twice when encoding by hand

```cpp
CBOR_TRY_ASSIGN(map, enc.start_map(2));
CBOR_TRY(map.entry("id", 1));
CBOR_TRY(map.entry("id", 2));     // a second "id", not an overwrite
CBOR_TRY(map.end());
```

The Encoder does not remove duplicates, so the map holds two `"id"` keys. This library reports `duplicate_key` / `duplicate_field` when decoding it, but another decoder may take the first value or the last: the same message reads differently in different implementations, which is a security problem at the protocol level. Write each key once; for a struct, encode through its field table and the library ensures it.

## 4. Checking Results

### 4.1 Dereferencing a `Result` without checking it

```cpp
auto msg = cbor::decode<Msg>(wire);
use(msg->id);                     // msg may hold an error
```

`Result` is `tl::expected`: dereferencing one that holds an error fails an assertion in debug builds and is undefined behavior in release builds. Check it first, or use `CBOR_TRY_ASSIGN`; see [USAGE §2.2](USAGE.md#22-checking-and-propagating-errors):

```cpp
auto msg = cbor::decode<Msg>(wire);
if (!msg) return cbor::unexpected(msg.error());
use(msg->id);
```

## 5. TEE

### 5.1 Parsing input in untrusted memory directly

```cpp
// host_buf lies in untrusted host memory, outside the enclave
auto root = cbor::parse(cbor::ByteView(host_buf, host_len));
```

After `parse()` has validated it, the host can still rewrite that memory; later accesses then work on the rewritten data and may read out of bounds. Copy the input into trusted memory first, then parse it; see [USAGE §3.4](USAGE.md#34-lifetime):

```cpp
std::vector<uint8_t> wire(host_buf, host_buf + host_len);  // copy into the enclave first
auto root = cbor::parse(wire);
```

## 6. C++20 Downstream Code

### 6.1 A conversion function that takes `std::span<const uint8_t>`

```cpp
inline cbor::ByteView cbor_in(std::span<const uint8_t> s) { return cbor::ByteView(s.data(), s.size()); }
auto root = cbor::parse(cbor_in(read_file()));  // the vector dies at the ';'
```

`root` dangles at once: `std::span<const uint8_t>` can be constructed from a temporary container, which turns this conversion function into a way around `parse()`'s check. Use the version USAGE recommends, constrained with `borrowed_range`, and a temporary container fails to compile; see "C++20 code and `std::span`" in [USAGE §1](USAGE.md#1-choosing-an-api).
