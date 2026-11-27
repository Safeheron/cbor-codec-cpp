# cbor-codec-cpp

A C++17 CBOR encoding and decoding library built on [Intel TinyCBOR](https://github.com/intel/tinycbor). A struct is encoded and decoded once it lists its fields in a table, and errors are returned as `Result<T>`, never thrown. Namespace `safeheron::cbor`.

The library is at version 0.x: until 1.0, any minor release may change the API.

## Features

- **Struct mapping**: add a static function `cbor_fields()` and a struct maps to a CBOR map with integer or text keys; with `cbor_elements()` it maps to an array by position. No code generation.
- **Strict decoding**: the whole input is validated up front (structure, UTF-8, nesting depth, trailing bytes), and duplicate or unknown fields are errors by default.
- **Errors you can locate**: an error carries the byte offset and the field path, and `format_error()` turns it into text.
- **Two ways to read**: `decode<T>()` returns an object that owns its data; `parse()` returns zero-copy views.
- **Flexible output**: encode into `std::vector`, `SecureBytes` or any byte container with `append` or `insert`, or into a fixed buffer.
- **Coexistence**: every name of the vendored TinyCBOR is renamed, so the library shares a program with libcbor or another copy of TinyCBOR without conflict.

## Quick Start

```cpp
#include <cbor-codec/cbor.h>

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
    std::optional<std::vector<uint8_t>> avatar;   // an empty optional is left out

    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&User::id),
                               cbor::field<2>(&User::name),
                               cbor::field<3>(&User::avatar));
    }
};

int main() {
    auto bytes = cbor::encode(User{42, "alice", std::nullopt});   // Result<std::vector<uint8_t>>
    if (!bytes) {
        std::cerr << cbor::format_error(bytes.error()) << '\n';
        return 1;
    }
    // {1: 42, 2: "alice"} = a2 01 18 2a 02 65 61 6c 69 63 65

    auto user = cbor::decode<User>(*bytes);   // Result<User>
    if (!user) {
        std::cerr << cbor::format_error<User>(user.error()) << '\n';
        return 1;
    }
    std::cout << user->id << ' ' << user->name << '\n';   // 42 alice
}
```

When decoding fails, `format_error<User>()` names the field. Decoding `{1: "x", 2: "y"}` as a `User`, for example, gives:

```text
type_mismatch at offset 2
  path: field(1)
  expected: unsigned integer
  actual: text string
```

## Common API

| To | Use |
| --- | --- |
| Encode an object to CBOR | `cbor::encode(value)`; for another output container, `cbor::encode<Out>(value)` |
| Decode CBOR into an object | `cbor::decode<T>(bytes)` |
| Append to an existing container | `cbor::encode_to(value, out)` |
| Encode into a fixed buffer | `cbor::encode_to(value, cbor::MutableByteView(buf))` |
| Look at the structure without defining a type | `cbor::parse(bytes)`, which returns a view |
| Encode item by item | `cbor::Encoder` |
| Encode and decode a type of your own | specialize `cbor::Codec<T>` |
| Turn an error into text | `cbor::format_error(err)`, `cbor::format_error<T>(err)` |
| Return early on error in a function that returns `Result` | `CBOR_TRY` / `CBOR_TRY_ASSIGN` (`<cbor-codec/try.h>`) |
| Check the version in use | `cbor::version()` (the library linked in), `CBOR_CODEC_VERSION_STRING` and the `CBOR_CODEC_VERSION_*` numbers (the headers compiled against) |

[USAGE.md](USAGE.md) covers all of it.

## Requirements

- A C++17 compiler. CI builds and tests with GCC and Clang on Linux, GCC also as 32-bit and with Ninja Multi-Config. The code is written for macOS and Windows too, but CI does not verify them yet.
- CMake 3.28 or later, both to build the library and for downstream projects that use the installed package.
- Two dependencies, installed beforehand (next section): tl::expected (`Result<T>`, header-only) and secure-buffer-cpp 0.11 (the byte views are its `sbuf::span`; a static library). TinyCBOR comes with the source.

Third-party licenses:

| Component | License | How it is used |
| --- | --- | --- |
| [TinyCBOR](https://github.com/intel/tinycbor) v7.0 | MIT | A renamed copy is included in `third_party/tinycbor/`, with its original [LICENSE](third_party/tinycbor/LICENSE), which is installed with the library |
| [tl::expected](https://github.com/TartanLlama/expected) 1.3.1 | CC0-1.0 | Dependency, installed separately |
| [secure-buffer-cpp](https://github.com/Safeheron/secure-buffer-cpp) 0.11.0 | Apache-2.0 | Dependency, installed separately |
| [GoogleTest](https://github.com/google/googletest) 1.14.0 | BSD-3-Clause | Downloaded only when the tests are built; never installed |

## Installing the Dependencies

```sh
cmake -DPREFIX=/path/to/deps -DCMAKE_BUILD_TYPE=Release -P scripts/install-deps.cmake
```

The script downloads the versions the library is tested with (tl::expected 1.3.1, secure-buffer 0.11.0), checks their SHA-256, builds them and installs them into `PREFIX`. secure-buffer is a static library and should be built the same way as this library: pass the script the same `-D` arguments you configure this library with for the compiler, toolchain file, build type and flags (`CMAKE_C_COMPILER`, `CMAKE_CXX_COMPILER`, `CMAKE_TOOLCHAIN_FILE`, `CMAKE_BUILD_TYPE`, `CMAKE_C_FLAGS`, `CMAKE_CXX_FLAGS` and so on; anything else goes in `-DDEPS_EXTRA_ARGS=...`), and use a separate `PREFIX` for each build configuration. This is a convention for keeping builds apart, not a claim that the outputs of different configurations can never be mixed. Then point `CMAKE_PREFIX_PATH` at that directory when building this library and downstream projects.

Any other way of installing them works too, as long as `find_package(tl-expected)` and `find_package(secure-buffer 0.11)` find them. Which versions a program uses in production, and that every part of it uses the same ones, is up to whoever builds and deploys it.

## Building, Testing and Installing

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/deps
cmake --build build -j
ctest --test-dir build
cmake --install build --prefix /path/to/cbor-codec
```

- The tests download GoogleTest v1.14.0. To build and install only the library, add `-DCBOR_CODEC_BUILD_TESTS=OFF`; nothing is downloaded then.
- Multi-config generators such as Visual Studio and Ninja Multi-Config need the configuration at every step: `cmake --build build --config Release`, `ctest --test-dir build -C Release`, `cmake --install build --config Release --prefix /path/to/cbor-codec`.
- Install one build configuration per prefix, and build downstream projects with the same configuration (a Release package for a Release downstream build). On Windows this also keeps the runtime library (`/MT` or `/MD`) the same.
- Other platforms, SGX enclaves included: the code does not depend on the platform, so build these sources the same way with that platform's toolchain and flags. In an SGX enclave, secure-buffer's `src/secure_memzero.cpp` must also be built with the enclave toolchain; see secure-buffer's [PLATFORMS.md](https://github.com/Safeheron/secure-buffer-cpp/blob/main/PLATFORMS.md).

| CMake option | Default | Effect |
| --- | --- | --- |
| `CBOR_CODEC_BUILD_TESTS` | `ON` | Build the tests (downloads GoogleTest). Never built as a subproject |
| `CBOR_CODEC_MAX_NESTING` | `256` | Deepest nesting `parse()` accepts; lower it where the stack is small. Compiled into the library, so it cannot be changed after installation |
| `CBOR_CODEC_SANITIZE` | `OFF` | Build with AddressSanitizer and UndefinedBehaviorSanitizer |
| `CBOR_CODEC_TEST_CXX_STANDARD` | `17` | The C++ standard the tests are compiled as (17, 20 or 23). The library itself is always built as C++17; 20 checks C++20 callers |

## Using the Library

Find an installed library with `find_package`:

```cmake
find_package(cbor-codec 0.2 REQUIRED)
target_link_libraries(your_app PRIVATE safeheron::cbor-codec)
```

When configuring the downstream project, `CMAKE_PREFIX_PATH` must hold both this library's install directory and that of its dependencies, for example `-DCMAKE_PREFIX_PATH="/path/to/cbor-codec;/path/to/deps"`.

The source can also be added to a project as a subproject (`add_subdirectory` or `FetchContent`). The parent project then provides the dependency targets first:

```cmake
find_package(tl-expected REQUIRED)         # defines tl::expected
find_package(secure-buffer 0.11 REQUIRED)  # defines safeheron::secure-buffer
add_subdirectory(third_party/cbor-codec-cpp)
target_link_libraries(your_app PRIVATE safeheron::cbor-codec)
```

As a subproject, the library builds no tests, adds no install rules, and leaves the parent's settings, such as `BUILD_TESTING`, as they are.

## Documentation

- [USAGE.md](USAGE.md): the user guide: decoding, encoding, type mapping, error handling, and working with secure-buffer-cpp.
- [PITFALLS.md](PITFALLS.md): common misuse, that is, wrong code that compiles; worth checking against when writing and reviewing code.
- [third_party/tinycbor/README.md](third_party/tinycbor/README.md): where the vendored TinyCBOR comes from, how it is renamed, and how to update it.

## License

Copyright 2026 Safeheron Inc. Licensed under the [Apache License 2.0](LICENSE). The vendored TinyCBOR is under the MIT license; see [third_party/tinycbor/LICENSE](third_party/tinycbor/LICENSE).
