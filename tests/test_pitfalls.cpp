// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// The wrong code of PITFALLS.md, one function per entry: compiled, never linked or run. Each
// entry is a misuse the library cannot reject at compile time; should one of them stop
// compiling, the build fails here, and PITFALLS.md must drop or move that entry.
#include <array>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <vector>
#include <cbor-codec/cbor.h>
#include <cbor-codec/try.h>
#if __has_include(<version>)
#include <version>
#endif
#if defined(__cpp_lib_span)   // C++20; MSVC keeps __cplusplus at 199711L by default
#include <span>
#endif

namespace cbor = safeheron::cbor;

namespace pitfalls {

// The application's own logic, as in USAGE.md: declared only, since nothing here is run.
std::vector<uint8_t> read_file();
std::vector<uint8_t> receive();
void use(cbor::ByteView bytes);
void use(std::int64_t value);
void send(const std::vector<uint8_t>& bytes);

struct Msg {
    std::int64_t id = 0;
    static constexpr auto cbor_fields() { return std::make_tuple(cbor::field<1>(&Msg::id)); }
};

// Zero-copy, encode-only fields.
struct Envelope {
    cbor::ByteView header;
    cbor::ByteView payload;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Envelope::header),
                               cbor::field<2>(&Envelope::payload));
    }
};

// 1.1
bool braced_temporary_array() {
    auto root = cbor::parse({{0x18, 0x2a}});
    return root.has_value();
}

// 1.2
void input_freed_while_viewed() {
    cbor::ByteView sig;
    {
        std::vector<uint8_t> wire = receive();
        auto root = cbor::parse(wire);
        if (root) sig = root->as_bytes_view().value_or(cbor::ByteView());
    }
    use(sig);
}

// 1.3
bool braced_view() {
    cbor::ByteView v({0x18, 0x2a});
    return cbor::parse(v).has_value();
}

// 1.4
std::array<uint8_t, 32> digest(cbor::ByteView bytes);
void temporary_array_viewed(Envelope& env, cbor::ByteView body) {
    cbor::ByteView d = digest(body);
    use(d);
    env.payload = digest(body);
}

// 2.1
void length_past_the_buffer(const Msg& msg) {
    uint8_t buf[16] = {};
    auto root = cbor::parse(cbor::ByteView(buf, 32));
    auto n = cbor::encode_to(msg, cbor::MutableByteView(buf, 32));
    (void)root;
    (void)n;
}

// 3.1
cbor::Result<void> value_refers_to_output(std::vector<uint8_t>& out, std::int64_t header,
                                          cbor::ByteView payload) {
    CBOR_TRY(cbor::encode_to(header, out));
    Envelope env{cbor::ByteView(out.data(), out.size()), payload};
    CBOR_TRY(cbor::encode_to(env, out));
    return {};
}

// 3.2
void partial_output_used(const Msg& msg) {
    std::vector<uint8_t> out;
    (void)cbor::encode_to(msg, out);
    send(out);
}

// 3.3
cbor::Result<void> duplicate_keys(cbor::Encoder& enc) {
    CBOR_TRY_ASSIGN(map, enc.start_map(2));
    CBOR_TRY(map.entry("id", 1));
    CBOR_TRY(map.entry("id", 2));
    return map.end();
}

// 4.1
void unchecked_result(const std::vector<uint8_t>& wire) {
    auto msg = cbor::decode<Msg>(wire);
    use(msg->id);
}

// 5.1
bool untrusted_memory_parsed(const uint8_t* host_buf, std::size_t host_len) {
    auto root = cbor::parse(cbor::ByteView(host_buf, host_len));
    return root.has_value();
}

#if defined(__cpp_lib_span)
// 6.1
inline cbor::ByteView cbor_in(std::span<const uint8_t> s) { return cbor::ByteView(s.data(), s.size()); }
bool span_adapter_takes_temporaries() {
    auto root = cbor::parse(cbor_in(read_file()));
    return root.has_value();
}
#endif

}  // namespace pitfalls
