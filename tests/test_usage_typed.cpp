// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

// USAGE.md §2, §5, §6.3 and §7: the typed-layer examples, verbatim apart from the harness around
// them and stand-ins for the downstream types they use (BN, CurvePoint, SecureBytes, and the
// application's verification functions).
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>
#include <cbor-codec/cbor.h>
#include <cbor-codec/try.h>
#include "hex.h"
#include "outcome.h"

namespace cbor = safeheron::cbor;

// ---------------------------------------------------------------------------------------------
// Stand-ins for downstream types.

namespace standin {

// secure-buffer-cpp's SecureAllocator: wipes on deallocate. Counts allocations of byte storage so
// a test can see which allocator a decoded member used. Only T = uint8_t is counted: MSVC's debug
// library also allocates a bookkeeping object (a container proxy) for every container through the
// rebound allocator, which says nothing about where the bytes went.
inline int secure_allocations = 0;

template <typename T>
struct SecureAllocator {
    using value_type = T;
    SecureAllocator() = default;
    template <typename U>
    SecureAllocator(const SecureAllocator<U>&) noexcept {}
    T* allocate(std::size_t n) {
        if constexpr (std::is_same_v<T, uint8_t>) ++secure_allocations;
        return std::allocator<T>{}.allocate(n);
    }
    void deallocate(T* p, std::size_t n) noexcept {
        std::memset(static_cast<void*>(p), 0, n * sizeof(T));
        std::allocator<T>{}.deallocate(p, n);
    }
    friend bool operator==(SecureAllocator, SecureAllocator) noexcept { return true; }
    friend bool operator!=(SecureAllocator, SecureAllocator) noexcept { return false; }
};

using SecureBytes = std::vector<uint8_t, SecureAllocator<uint8_t>>;

template <std::size_t N>
SecureBytes make_secure_bytes() {
    return SecureBytes(N);
}

// crypto-suites' BN, reduced to what Bn32BE needs: a non-negative integer as big-endian bytes.
class BN {
public:
    BN() = default;
    static BN FromBytesBE(const uint8_t* data, std::size_t n) {
        BN out;
        while (n > 0 && *data == 0) {
            ++data;
            --n;
        }
        out.be_.assign(data, data + n);
        return out;
    }
    std::size_t ByteLength() const { return be_.size(); }
    void ToBytes32BE(uint8_t* out, std::size_t n) const {
        std::memset(out, 0, n);
        std::copy(be_.begin(), be_.end(), out + (n - be_.size()));
    }
    bool operator==(const BN& other) const { return be_ == other.be_; }

private:
    std::vector<uint8_t> be_;   // no leading zeros
};

// crypto-suites' CurvePoint, reduced to one-byte coordinates: [1, crv, h'02 x'] compressed,
// [1, crv, h'04 x y'] uncompressed.
struct CurvePoint {
    uint64_t crv = 0;
    uint8_t  x   = 0;
    uint8_t  y   = 0;
    bool operator==(const CurvePoint& o) const { return crv == o.crv && x == o.x && y == o.y; }
};

template <bool Compressed>
struct PointCodec {
    static cbor::Result<void> encode(cbor::Encoder& enc, const CurvePoint& p) {
        auto array = enc.start_array(3);
        if (!array) return cbor::unexpected(array.error());
        CBOR_TRY(array->add(1));
        CBOR_TRY(array->add(p.crv));
        if constexpr (Compressed) {
            CBOR_TRY(array->add(std::array<uint8_t, 2>{0x02, p.x}));
        } else {
            CBOR_TRY(array->add(std::array<uint8_t, 3>{0x04, p.x, p.y}));
        }
        return array->end();
    }
    static cbor::Result<CurvePoint> decode(cbor::ValueView v) {
        using Wire = std::tuple<uint64_t, uint64_t, std::vector<uint8_t>>;
        CBOR_TRY_ASSIGN(wire, cbor::decode<Wire>(v));
        const auto& [version, crv, bytes] = wire;
        const std::size_t size = Compressed ? 2 : 3;
        if (version != 1 || bytes.size() != size || bytes[0] != (Compressed ? 0x02 : 0x04)) {
            return cbor::unexpected(cbor::Error{cbor::ErrorCode::invalid_value, v.offset()});
        }
        return CurvePoint{crv, bytes[1], Compressed ? uint8_t{0} : bytes[2]};
    }
};

using UncompressedPoint = PointCodec<false>;

}  // namespace standin

template <>
struct cbor::Codec<standin::CurvePoint> : standin::PointCodec<true> {};

using standin::BN;
using standin::CurvePoint;
using standin::UncompressedPoint;

// ---------------------------------------------------------------------------------------------
// §2.1, §2.2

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

cbor::Result<User> round_trip(const User& user) {
    CBOR_TRY_ASSIGN(bytes, cbor::encode(user));
    return cbor::decode<User>(bytes);
}

TEST(UsageTyped, QuickStart) {
    User u{42, "alice", std::nullopt};

    auto bytes = cbor::encode(u);
    ASSERT_TRUE(bytes) << cbor::format_error(bytes.error());
    EXPECT_EQ(to_hex(*bytes), "a2 01 18 2a 02 65 61 6c 69 63 65");

    auto back = cbor::decode<User>(*bytes);
    ASSERT_TRUE(back) << cbor::format_error(back.error());
    EXPECT_TRUE(back->id == u.id && back->name == u.name && !back->avatar);

    auto again = round_trip(User{1, "b", std::vector<uint8_t>{9}});
    ASSERT_EQ(outcome(again), "ok");
    EXPECT_EQ(again->avatar, std::optional<std::vector<uint8_t>>(std::vector<uint8_t>{9}));
}

TEST(UsageTyped, UnknownFieldsAreRejectedUnlessAllowed) {
    auto r = cbor::decode<User>(hex("a3 01 18 2a 02 65 61 6c 69 63 65 09 00"));   // {..., 9: 0}
    ASSERT_EQ(outcome(r), "unknown_field");
    EXPECT_EQ(r.error().offset, 11u);
}

// ---------------------------------------------------------------------------------------------
// §5.1, §5.2

struct Pair {
    uint64_t id;
    std::string name;

    static constexpr auto cbor_elements() {
        return std::make_tuple(
            cbor::element(&Pair::id),
            cbor::element(&Pair::name));
    }
};

struct Msg {
    std::optional<std::vector<uint8_t>> nonce;

    static constexpr auto cbor_fields() {
        return std::make_tuple(
            cbor::field<1>(&Msg::nonce, cbor::nullable));
    }
};

TEST(UsageTyped, ElementTableAndNullable) {
    EXPECT_EQ(to_hex(*cbor::encode(Pair{42, "alice"})), "82 18 2a 65 61 6c 69 63 65");

    EXPECT_EQ(to_hex(*cbor::encode(Msg{})), "a1 01 f6");
    auto null_nonce = cbor::decode<Msg>(hex("a1 01 f6"));
    ASSERT_EQ(outcome(null_nonce), "ok");
    EXPECT_FALSE(null_nonce->nonce);
    auto absent = cbor::decode<Msg>(hex("a0"));
    ASSERT_EQ(outcome(absent), "ok");
    EXPECT_FALSE(absent->nonce);
}

// ---------------------------------------------------------------------------------------------
// §5.3

struct Timestamp { int64_t epoch_seconds; };

template <>
struct cbor::Codec<Timestamp> {
    static cbor::Result<void> encode(cbor::Encoder& enc, const Timestamp& t) {
        if (auto r = enc.encode_tag(1); !r) return r;  // the tag and the integer are one item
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

struct Event {
    Timestamp              at;
    std::vector<Timestamp> history;
    static constexpr auto cbor_fields() {
        return std::make_tuple(cbor::field<1>(&Event::at), cbor::field<2>(&Event::history));
    }
};

TEST(UsageTyped, CustomCodec) {
    EXPECT_EQ(to_hex(*cbor::encode(Timestamp{1700000000})), "c1 1a 65 53 f1 00");
    auto t = cbor::decode<Timestamp>(hex("c1 1a 65 53 f1 00"));
    ASSERT_EQ(outcome(t), "ok");
    EXPECT_EQ(t->epoch_seconds, 1700000000);
    EXPECT_EQ(outcome(cbor::decode<Timestamp>(hex("c2 01"))), "type_mismatch");   // tag 2

    const Event e{{1}, {{2}, {-3}}};
    auto bytes = cbor::encode(e);
    ASSERT_EQ(outcome(bytes), "ok");
    EXPECT_EQ(to_hex(*bytes), "a2 01 c1 01 02 82 c1 02 c1 22");
    auto back = cbor::decode<Event>(*bytes);
    ASSERT_EQ(outcome(back), "ok");
    EXPECT_EQ(back->history[1].epoch_seconds, -3);
}

// ---------------------------------------------------------------------------------------------
// §5.4

using standin::SecureBytes;
using standin::make_secure_bytes;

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
        return BN::FromBytesBE(bytes->data(), 32);  // reads the view directly, no byte copy
    }
};

enum class MessageType {
    keygen_round1,
    keygen_round2
};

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

// Reuses an existing Codec as the type's default Codec.
template <> struct cbor::Codec<MessageType> : MessageTypeCodec {};

TEST(UsageTyped, ExternalTypesAndFieldOverrides) {
    const KeyShare share{1, BN::FromBytesBE(hex("01 02").data(), 2), {1, 5, 6}, {1, 7, 8}, std::nullopt};
    auto bytes = cbor::encode(share);
    ASSERT_EQ(outcome(bytes), "ok");
    std::string bn = "58 20";
    for (int i = 0; i < 30; ++i) bn += " 00";
    bn += " 01 02";
    EXPECT_EQ(to_hex(*bytes), "a5 01 01 02 " + bn + " 03 83 01 01 42 02 05 04 83 01 01 43 04 07 08 05 f6");

    auto back = cbor::decode<KeyShare>(*bytes);
    ASSERT_EQ(outcome(back), "ok");
    EXPECT_TRUE(back->share == share.share);
    EXPECT_TRUE(back->pub == (CurvePoint{1, 5, 0}));   // compressed: no y
    EXPECT_TRUE(back->nonce_point == share.nonce_point);
    EXPECT_FALSE(back->aux);

    EXPECT_EQ(to_hex(*cbor::encode(MessageType::keygen_round2)), "02");
    EXPECT_EQ(cbor::decode<MessageType>(hex("01")).value_or(MessageType::keygen_round2),
              MessageType::keygen_round1);
    EXPECT_EQ(outcome(cbor::decode<MessageType>(hex("03"))), "invalid_value");
}

// ---------------------------------------------------------------------------------------------
// §6.3

struct SecretShare {
    uint64_t    index;
    SecureBytes share;  // decoded into SecureAllocator memory

    static constexpr auto cbor_fields() {
        return std::make_tuple(
            cbor::field<1>(&SecretShare::index),
            cbor::field<2>(&SecretShare::share));
    }
};

cbor::Result<SecureBytes> reencode_secret(cbor::ByteView wire) {
    auto ks = cbor::decode<SecretShare>(wire);  // ks->share wipes its memory on destruction
    if (!ks) return cbor::unexpected(ks.error());
    auto bytes = cbor::encode<SecureBytes>(*ks);  // the output container uses SecureAllocator too
    if (!bytes) return cbor::unexpected(bytes.error());
    return bytes;
}

TEST(UsageTyped, SecretFieldUsesItsAllocator) {
    const auto wire = hex("a2 01 03 02 42 aa bb");
    const int before = standin::secure_allocations;
    auto ks = cbor::decode<SecretShare>(wire);
    ASSERT_EQ(outcome(ks), "ok");
    EXPECT_EQ(standin::secure_allocations, before + 1);   // the share, and nothing else
    EXPECT_EQ(ks->share, (SecureBytes{0xaa, 0xbb}));

    auto again = reencode_secret(cbor::ByteView(wire.data(), wire.size()));
    ASSERT_EQ(outcome(again), "ok");
    EXPECT_TRUE(std::equal(again->begin(), again->end(), wire.begin(), wire.end()));
}

// ---------------------------------------------------------------------------------------------
// §7

// COSE_Sign1 = [protected: bstr, unprotected: map, payload: bstr, signature: bstr]
struct CoseSign1 {
    std::vector<uint8_t> protected_header;
    cbor::Ignore         unprotected;  // skipped on decode, so CoseSign1 is decode-only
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
    static constexpr auto cbor_fields() {  // other COSE header labels are skipped
        return cbor::allow_unknown_fields(std::make_tuple(cbor::field<1>(&CoseProtected::alg)));
    }
};

struct AttestationDocument {
    std::string module_id;
    uint64_t timestamp;  // milliseconds
    std::string digest;  // "SHA384"
    std::map<uint8_t, std::array<uint8_t, 48>> pcrs;
    std::vector<uint8_t> certificate;  // DER
    std::vector<std::vector<uint8_t>> cabundle;  // DER chain
    std::optional<std::vector<uint8_t>> public_key;
    std::optional<std::vector<uint8_t>> user_data;
    std::optional<std::vector<uint8_t>> nonce;

    static constexpr auto cbor_fields() {  // keys AWS adds later are skipped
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
    std::vector<uint8_t> external_aad;  // empty for Nitro
    std::vector<uint8_t> payload;

    static constexpr auto cbor_elements() {
        return std::make_tuple(
            cbor::element(&SigStructure::context),
            cbor::element(&SigStructure::protected_header),
            cbor::element(&SigStructure::external_aad),
            cbor::element(&SigStructure::payload));
    }
};

namespace app {

// What the application's checks were given.
struct Seen {
    std::vector<uint8_t> chain_certificate;
    std::size_t          chain_length = 0;
    std::vector<uint8_t> to_be_signed;
    std::size_t          pcr_count = 0;
};
inline Seen seen;

const std::vector<uint8_t> kSignature = {0x5a, 0x5a};

bool verify_chain(const std::vector<uint8_t>& certificate,
                  const std::vector<std::vector<uint8_t>>& cabundle, cbor::ByteView root) {
    seen.chain_certificate = certificate;
    seen.chain_length      = cabundle.size();
    return !root.empty();
}

bool verify_es384(const std::vector<uint8_t>&, const std::vector<uint8_t>& to_be_signed,
                  const std::vector<uint8_t>& signature) {
    seen.to_be_signed = to_be_signed;
    return signature == kSignature;
}

bool check_pcrs(const std::map<uint8_t, std::array<uint8_t, 48>>& pcrs) {
    seen.pcr_count = pcrs.size();
    return pcrs.count(0) == 1;
}

}  // namespace app

using app::check_pcrs;
using app::verify_chain;
using app::verify_es384;

cbor::Result<bool> verify_attestation(cbor::ByteView document_bytes,
                                     cbor::ByteView expected_nonce,
                                     cbor::ByteView nitro_root_ca_der) {
    // 1. COSE_Sign1, untagged or under one tag 18.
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

    // 2. {1: alg} from the protected byte string; only ES384.
    auto hdr = cbor::decode<CoseProtected>(cose->protected_header);
    if (!hdr) return cbor::unexpected(hdr.error());
    if (hdr->alg != -35) return false;

    // 3. The payload; its original bytes are kept for step 5.
    auto doc = cbor::decode<AttestationDocument>(cose->payload);
    if (!doc) return cbor::unexpected(doc.error());

    // 4. The certificate chain must lead to the pinned Nitro root CA.
    if (!verify_chain(doc->certificate, doc->cabundle, nitro_root_ca_der)) return false;

    // 5. Sig_structure from the original protected and payload bytes, never re-encoded.
    SigStructure sig_input{"Signature1", cose->protected_header, {}, cose->payload};
    auto to_be_signed = cbor::encode(sig_input);  // Result<std::vector<uint8_t>>
    if (!to_be_signed) return cbor::unexpected(to_be_signed.error());
    if (!verify_es384(doc->certificate, *to_be_signed, cose->signature)) return false;

    // 6. Nonce and PCRs. The four-iterator std::equal compares length and content.
    if (!doc->nonce ||
        !std::equal(doc->nonce->begin(), doc->nonce->end(),
                    expected_nonce.begin(), expected_nonce.end())) {
        return false;
    }
    return check_pcrs(doc->pcrs);
}

namespace {

struct Wire {
    std::vector<uint8_t> protected_header;
    std::vector<uint8_t> payload;
    std::vector<uint8_t> document;
};

// A COSE_Sign1 document as the enclave would send it. CoseSign1 is decode-only, so the outer
// array is written by hand; the unprotected header is a map with a tagged value in it.
Wire make_document(std::optional<uint64_t> tag, int64_t alg, std::vector<uint8_t> nonce) {
    Wire w;
    w.protected_header = *cbor::encode(CoseProtected{alg});

    AttestationDocument doc{};
    doc.module_id   = "i-0123-enc0123";
    doc.timestamp   = 1700000000000;
    doc.digest      = "SHA384";
    doc.pcrs[0].fill(0xaa);
    doc.pcrs[1].fill(0xbb);
    doc.certificate = {0x30, 0x01};
    doc.cabundle    = {{0x30, 0x02}, {0x30, 0x03}};
    doc.nonce       = std::move(nonce);
    w.payload       = *cbor::encode(doc);

    cbor::Encoder enc(w.document);
    if (tag) (void)enc.encode_tag(*tag);
    auto array = enc.start_array(4);
    (void)array->add(w.protected_header);
    auto unprotected = array->start_map(1);
    (void)unprotected->entry(4, Timestamp{5});
    (void)unprotected->end();
    (void)array->add(w.payload);
    (void)array->add(app::kSignature);
    (void)array->end();
    EXPECT_EQ(outcome(enc.finish()), "ok");
    return w;
}

// The Sig_structure the signature covers, written by hand.
std::vector<uint8_t> expected_sig_structure(const Wire& w) {
    std::vector<uint8_t> out;
    cbor::Encoder enc(out);
    auto array = enc.start_array(4);
    (void)array->add("Signature1");
    (void)array->add(w.protected_header);
    (void)array->add(std::vector<uint8_t>{});
    (void)array->add(w.payload);
    (void)array->end();
    EXPECT_EQ(outcome(enc.finish()), "ok");
    return out;
}

const std::vector<uint8_t> kNonce  = {1, 2, 3};
const std::vector<uint8_t> kRootCa = {0x30, 0x00};

// The application's own one-line helper: a function taking a ByteView (secure-buffer's span) does
// not take a container, which has to be viewed explicitly.
cbor::ByteView bytes_of(const std::vector<uint8_t>& v) {
    return cbor::ByteView(v.data(), v.size());
}

}  // namespace

TEST(UsageTyped, NitroAttestationVerifies) {
    const Wire w = make_document(18, -35, kNonce);
    EXPECT_EQ(to_hex(w.protected_header), "a1 01 38 22");

    app::seen = {};
    auto ok = verify_attestation(bytes_of(w.document), bytes_of(kNonce), bytes_of(kRootCa));
    ASSERT_EQ(outcome(ok), "ok");
    EXPECT_TRUE(*ok);
    EXPECT_EQ(app::seen.to_be_signed, expected_sig_structure(w));
    EXPECT_EQ(app::seen.chain_certificate, (std::vector<uint8_t>{0x30, 0x01}));
    EXPECT_EQ(app::seen.chain_length, 2u);
    EXPECT_EQ(app::seen.pcr_count, 2u);

    auto untagged = verify_attestation(bytes_of(make_document(std::nullopt, -35, kNonce).document),
                                       bytes_of(kNonce), bytes_of(kRootCa));
    ASSERT_EQ(outcome(untagged), "ok");
    EXPECT_TRUE(*untagged);
}

TEST(UsageTyped, NitroAttestationRejects) {
    EXPECT_FALSE(*verify_attestation(bytes_of(make_document(17, -35, kNonce).document),
                                     bytes_of(kNonce), bytes_of(kRootCa)));
    EXPECT_FALSE(*verify_attestation(bytes_of(make_document(18, -7, kNonce).document),
                                     bytes_of(kNonce), bytes_of(kRootCa)));
    EXPECT_FALSE(*verify_attestation(bytes_of(make_document(18, -35, {1, 2}).document),
                                     bytes_of(kNonce), bytes_of(kRootCa)));

    // A PCR of the wrong length is a decoding error; the path names the field and the entry.
    std::vector<uint8_t> short_pcr;
    {
        cbor::Encoder enc(short_pcr);
        auto map = enc.start_map(1);
        (void)map->entry("pcrs", std::map<uint8_t, std::vector<uint8_t>>{{3, {1}}});
        (void)map->end();
        ASSERT_EQ(outcome(enc.finish()), "ok");
    }
    auto bad = cbor::decode<AttestationDocument>(short_pcr);
    ASSERT_EQ(outcome(bad), "length_mismatch");
    EXPECT_EQ(cbor::format_error<AttestationDocument>(bad.error()),
              "length_mismatch at pcrs.entry(0).value, offset 8: "
              "the length does not match the type");
}

TEST(UsageTyped, NitroTypesSkipLabelsTheyDoNotDeclare) {
    auto hdr = cbor::decode<CoseProtected>(hex("a2 01 38 22 04 41 01"));   // {1: -35, 4: h'01'}
    ASSERT_EQ(outcome(hdr), "ok");
    EXPECT_EQ(hdr->alg, -35);
}
