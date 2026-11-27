// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "cbor-codec/byte_view.h"
#include "cbor-codec/codec_fwd.h"
#include "cbor-codec/detail/encoder_frame.h"
#include "cbor-codec/detail/output.h"
#include "cbor-codec/error.h"

namespace safeheron::cbor {

class ArrayEncoder;
class MapEncoder;

// Single-pass CBOR writer (USAGE.md §4.4): every item goes straight into the caller's container
// or fixed buffer, in order. No length precomputation, no intermediate buffer, no rollback: a
// failed encoding leaves partial output that is not valid CBOR.
//
// The first returned error is kept: the Encoder enters `failed`, writes nothing more, and every
// later call returns that error. A Codec that throws leaves the Encoder failed without a
// recorded error; later calls then report encoder_misuse. Error offsets are 0 on this side.
//
// The Encoder& API (primitives, encode, start_array/start_map, finish) writes at the root, or,
// while a Codec runs inside add()/entry()/encode(), at the position that Codec is filling.
class Encoder {
public:
    // Appends after `out`'s existing content; `out` must outlive the Encoder. `out` needs
    // append(const uint8_t*, size_t), or insert(end, first, last) with a uint8_t / std::byte
    // value_type; append wins when both exist. A fixed buffer goes through the MutableByteView
    // overload.
    //
    // Values encoded through this Encoder must not refer to any of `out`'s memory, however the
    // reference was obtained; doing so is undefined behavior: any write may reallocate `out` and
    // leave such a reference dangling (PITFALLS.md §3.1). Detection is a best-effort backstop:
    // when `out` has a const data() returning a pointer to bytes and a size(), a byte or text
    // string inside its current content is input_overlaps_output; one into storage `out` has
    // already left goes unnoticed.
    template <typename Container,
              std::enable_if_t<!detail::is_writable_span_v<Container>, int> = 0>
    explicit Encoder(Container& out) noexcept {
        static_assert(detail::is_output_container_v<Container>,
                      "Container must support append() or insert(); "
                      "for a fixed buffer pass cbor::MutableByteView(buf)");
        if constexpr (detail::is_output_container_v<Container>) {
            sink_.out = &out;
            if constexpr (detail::has_byte_storage_v<Container>) {
                sink_.overlaps = &detail::content_overlaps<Container>;
            }
            sfh_cbor_encoder_init_writer(&root_.enc, &detail::write_chunk<Container>, &sink_);
        }
    }

    // Writes into `buffer`, a writable span of any length (a MutableByteView), from its start;
    // running out of space is buffer_too_small. Values encoded must not refer to any of
    // `buffer`'s memory (undefined behavior); a byte or text string inside it is currently
    // reported as input_overlaps_output. A buffer with a null data() and a non-zero size leaves
    // the Encoder failed with invalid_view.
    template <typename Buffer, std::enable_if_t<detail::is_writable_span_v<Buffer>, int> = 0>
    explicit Encoder(Buffer buffer) noexcept : Encoder(FixedBuffer{}, buffer) {}

    Encoder(const Encoder&) = delete;
    Encoder& operator=(const Encoder&) = delete;
    Encoder(Encoder&&) = delete;              // TinyCBOR keeps a pointer to sink_
    Encoder& operator=(Encoder&&) = delete;

    [[nodiscard]] Result<void> encode_uint(std::uint64_t value);
    [[nodiscard]] Result<void> encode_int(std::int64_t value);
    [[nodiscard]] Result<void> encode_bool(bool value);
    [[nodiscard]] Result<void> encode_null();
    [[nodiscard]] Result<void> encode_undefined();
    // Invalid UTF-8 writes nothing. For both: a null data() with a non-zero size is invalid_view.
    [[nodiscard]] Result<void> encode_text(std::string_view text);
    [[nodiscard]] Result<void> encode_bytes(ByteView bytes);
    // From a contiguous uint8_t container (a temporary one included: it is consumed at once).
    template <typename C, std::enable_if_t<detail::is_byte_container_v<C>, int> = 0>
    [[nodiscard]] Result<void> encode_bytes(const C& bytes) {
        return encode_bytes(detail::to_byte_view(bytes));
    }
    [[nodiscard]] Result<void> encode_tag(std::uint64_t tag);   // tag + the next item = ONE item

    // One item through Codec<T>, which must write exactly one item (USAGE.md §5.3).
    template <typename T>
    [[nodiscard]] Result<void> encode(const T& value) {
        return encode_item(target_, value);
    }

    [[nodiscard]] Result<ArrayEncoder> start_array(std::size_t count);
    [[nodiscard]] Result<MapEncoder>   start_map(std::size_t count);

    // Exactly one top-level item, no open container, no failure: the bytes this Encoder wrote.
    [[nodiscard]] Result<std::size_t> finish();

private:
    friend class ArrayEncoder;
    friend class MapEncoder;

    struct FixedBuffer {};
    Encoder(FixedBuffer, MutableByteView buffer) noexcept;

    enum class State : std::uint8_t { active, finished, failed };

    // Points the Encoder& API at the level a Codec is filling for the duration of its call. If
    // the Codec throws, the scope ends without release() and the Encoder is failed.
    class TargetScope {
    public:
        TargetScope(Encoder& encoder, std::size_t level) noexcept
            : encoder_(encoder), saved_(encoder.target_) {
            encoder.target_ = level;
            ++encoder.in_codec_;
        }
        TargetScope(const TargetScope&) = delete;
        TargetScope& operator=(const TargetScope&) = delete;
        ~TargetScope() {
            encoder_.target_ = saved_;
            --encoder_.in_codec_;
            if (!released_) encoder_.fail_by_exception();
        }
        void release() noexcept { released_ = true; }

    private:
        Encoder&    encoder_;
        std::size_t saved_;
        bool        released_ = false;
    };

    std::size_t depth() const noexcept { return nested_.size(); }
    detail::Frame& frame(std::size_t level) noexcept {
        return level == 0 ? root_ : nested_[level - 1];
    }

    Result<void> usable() const;
    Result<void> record_failure(Error error);
    Result<void> record_failure(ErrorCode code) { return record_failure(Error{code, 0}); }
    void fail_by_exception() noexcept;
    Result<void> engine(SfhCborError error);
    Result<void> item(SfhCborError error);
    Result<void> writable(std::size_t level, std::size_t slots);
    Result<void> check_handle(std::size_t level, std::uint64_t serial);
    Result<SfhCborEncoder*> begin_write();
    bool overlaps_output(const void* data, std::size_t len) const noexcept;
    static bool representable(detail::FrameKind kind, std::size_t count) noexcept;
    Result<std::uint64_t> open(std::size_t level, detail::FrameKind kind, std::size_t count);
    Result<void> close(std::size_t level, std::uint64_t serial);

    template <typename T>
    Result<void> encode_item(std::size_t level, const T& value);

    detail::Frame              root_{};
    std::vector<detail::Frame> nested_;
    detail::Sink               sink_{};
    std::uint8_t*              buffer_ = nullptr;   // fixed-buffer mode: where output starts
    std::size_t                buffer_size_ = 0;
    std::uint8_t               empty_  = 0;         // stands in for an empty fixed buffer
    std::size_t                target_ = 0;         // level the Encoder& API writes at
    std::size_t                in_codec_ = 0;       // Codec calls in progress; finish() needs none
    std::uint64_t              next_serial_ = 1;
    State                      state_ = State::active;
    bool                       has_error_ = false;
    bool                       tag_pending_ = false;  // a tag was written, its item is still due
    Error                      first_error_{};
};

// Writes the elements of one definite-length array. Not copyable; moving transfers the handle
// and leaves the source unusable (encoder_misuse). The destructor neither writes nor checks.
// A handle must not outlive its Encoder.
class ArrayEncoder {
public:
    ArrayEncoder(ArrayEncoder&& other) noexcept
        : encoder_(std::exchange(other.encoder_, nullptr)), level_(other.level_),
          serial_(other.serial_) {}
    ArrayEncoder& operator=(ArrayEncoder&& other) noexcept {
        if (this != &other) {
            encoder_ = std::exchange(other.encoder_, nullptr);
            level_ = other.level_;
            serial_ = other.serial_;
        }
        return *this;
    }
    ArrayEncoder(const ArrayEncoder&) = delete;
    ArrayEncoder& operator=(const ArrayEncoder&) = delete;

    // One element through Codec<T>; more elements than declared is too_many_items.
    template <typename T>
    [[nodiscard]] Result<void> add(const T& value) {
        if (encoder_ == nullptr) return fail(ErrorCode::encoder_misuse);
        if (auto r = encoder_->check_handle(level_, serial_); !r) return r;
        return encoder_->encode_item(level_, value);
    }

    [[nodiscard]] Result<ArrayEncoder> start_array(std::size_t count);   // nested, as one element
    [[nodiscard]] Result<MapEncoder>   start_map(std::size_t count);
    [[nodiscard]] Result<void> end();   // closes; fewer elements than declared is too_few_items

private:
    friend class Encoder;
    friend class MapEncoder;
    ArrayEncoder(Encoder* encoder, std::size_t level, std::uint64_t serial) noexcept
        : encoder_(encoder), level_(level), serial_(serial) {}

    Encoder*      encoder_;
    std::size_t   level_;
    std::uint64_t serial_;
};

// Writes the pairs of one definite-length map; count is in pairs. Same move and lifetime rules
// as ArrayEncoder. There is no start_array(count) without a key: the map never exposes a state
// where a key is written and its value pending.
class MapEncoder {
public:
    MapEncoder(MapEncoder&& other) noexcept
        : encoder_(std::exchange(other.encoder_, nullptr)), level_(other.level_),
          serial_(other.serial_) {}
    MapEncoder& operator=(MapEncoder&& other) noexcept {
        if (this != &other) {
            encoder_ = std::exchange(other.encoder_, nullptr);
            level_ = other.level_;
            serial_ = other.serial_;
        }
        return *this;
    }
    MapEncoder(const MapEncoder&) = delete;
    MapEncoder& operator=(const MapEncoder&) = delete;

    // One pair: key, then value, each through its Codec. Not a transaction: if the value fails,
    // the key stays written. No deduplication.
    template <typename K, typename V>
    [[nodiscard]] Result<void> entry(const K& key, const V& value) {
        if (auto r = begin_pair(); !r) return r;
        if (auto r = encoder_->encode_item(level_, key); !r) return r;
        return encoder_->encode_item(level_, value);
    }

    // One pair whose value is a nested container: writes `key`, then opens the container.
    template <typename K>
    [[nodiscard]] Result<ArrayEncoder> start_array(const K& key, std::size_t count) {
        if (auto r = begin_pair(); !r) return unexpected(r.error());
        if (!Encoder::representable(detail::FrameKind::array, count)) {
            return unexpected(encoder_->record_failure(ErrorCode::encoder_misuse).error());
        }
        if (auto r = encoder_->encode_item(level_, key); !r) return unexpected(r.error());
        auto serial = encoder_->open(level_, detail::FrameKind::array, count);
        if (!serial) return unexpected(serial.error());
        return ArrayEncoder(encoder_, level_ + 1, *serial);
    }
    template <typename K>
    [[nodiscard]] Result<MapEncoder> start_map(const K& key, std::size_t count) {
        if (auto r = begin_pair(); !r) return unexpected(r.error());
        if (!Encoder::representable(detail::FrameKind::map, count)) {
            return unexpected(encoder_->record_failure(ErrorCode::encoder_misuse).error());
        }
        if (auto r = encoder_->encode_item(level_, key); !r) return unexpected(r.error());
        auto serial = encoder_->open(level_, detail::FrameKind::map, count);
        if (!serial) return unexpected(serial.error());
        return MapEncoder(encoder_, level_ + 1, *serial);
    }

    [[nodiscard]] Result<void> end();   // closes; fewer pairs than declared is too_few_items

private:
    friend class Encoder;
    friend class ArrayEncoder;
    MapEncoder(Encoder* encoder, std::size_t level, std::uint64_t serial) noexcept
        : encoder_(encoder), level_(level), serial_(serial) {}

    Result<void> begin_pair();

    Encoder*      encoder_;
    std::size_t   level_;
    std::uint64_t serial_;
};

// Runs Codec<T> for one item at `level` and checks the Codec contract: exactly one item (a tag
// chain plus its tagged value; no tag left waiting for a value), no container left open. The
// Encoder& the Codec receives writes at `level` meanwhile.
template <typename T>
Result<void> Encoder::encode_item(std::size_t level, const T& value) {
    static_assert(detail::has_codec_encode_v<T>,
                  "no Codec<T>::encode for this type: specialise cbor::Codec<T>, give the struct "
                  "a public static constexpr cbor_fields() or cbor_elements(), or include "
                  "<cbor-codec/cbor.h> for the built-in mappings");
    if (auto r = writable(level, 1); !r) return r;
    const std::uint64_t serial = frame(level).serial;
    const std::size_t before = detail::slots_left(frame(level));
    Result<void> result;
    {
        TargetScope scope(*this, level);
        result = Codec<T>::encode(*this, value);
        scope.release();
    }
    if (!result) return record_failure(result.error());
    // A Codec that ignored a refused write still leaves the Encoder failed: report that error.
    if (auto r = usable(); !r) return r;
    // Exactly one complete item (no tag left waiting for its value), in the same container.
    if (depth() != level || frame(level).serial != serial ||
        before - detail::slots_left(frame(level)) != 1 || tag_pending_) {
        return record_failure(ErrorCode::encoder_misuse);
    }
    return {};
}

}  // namespace safeheron::cbor
