// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include "cbor-codec/encoder.h"

#include <new>

#include "cbor-codec/detail/utf8.h"

namespace safeheron::cbor {

namespace {

// TinyCBOR copies string payloads with memcpy in fixed-buffer mode; an empty view or string_view
// may carry a null data pointer, which memcpy must not receive even for zero bytes.
const std::uint8_t kNoBytes = 0;

}  // namespace

Encoder::Encoder(FixedBuffer, MutableByteView buffer) noexcept {
    // A null pointer with a non-zero size breaks the span's precondition: the Encoder starts
    // failed (invalid_view) and TinyCBOR gets an empty buffer, never address 0.
    if (buffer.data() == nullptr && !buffer.empty()) {
        (void)record_failure(ErrorCode::invalid_view);
        buffer = MutableByteView();
    }
    buffer_ = buffer.empty() ? &empty_ : buffer.data();
    buffer_size_ = buffer.size();
    sfh_cbor_encoder_init(&root_.enc, buffer_, buffer.size(), 0);
}

Result<void> Encoder::usable() const {
    if (state_ == State::finished) return fail(ErrorCode::encoder_misuse);
    if (state_ == State::failed) {
        return unexpected(has_error_ ? first_error_ : Error{ErrorCode::encoder_misuse, 0});
    }
    return {};
}

Result<void> Encoder::record_failure(Error error) {
    if (state_ == State::active) {
        state_ = State::failed;
        has_error_ = true;
        first_error_ = error;
    }
    return unexpected(has_error_ ? first_error_ : Error{ErrorCode::encoder_misuse, 0});
}

void Encoder::fail_by_exception() noexcept {
    if (state_ == State::active) state_ = State::failed;
}

Result<void> Encoder::engine(SfhCborError error) {
    // The sink first: it records what the container threw, which TinyCBOR's error code does not
    // carry (a container's out-of-memory is not buffer_too_small).
    if (sink_.failed) return record_failure(sink_.error);
    if (error == SfhCborNoError) return {};
    if (buffer_ != nullptr && error == SfhCborErrorOutOfMemory) {
        return record_failure(ErrorCode::buffer_too_small);
    }
    if (error == SfhCborErrorTooManyItems) return record_failure(ErrorCode::too_many_items);
    if (error == SfhCborErrorTooFewItems) return record_failure(ErrorCode::too_few_items);
    return record_failure(ErrorCode::output_error);
}

// An item (not a tag) reached the engine: on success it completes any pending tag chain.
Result<void> Encoder::item(SfhCborError error) {
    auto r = engine(error);
    if (r) tag_pending_ = false;
    return r;
}

// The next item goes to `level`: the Encoder is usable, no deeper container is open, and the
// level has room. A second top-level item is misuse; one element too many is too_many_items.
Result<void> Encoder::writable(std::size_t level, std::size_t slots) {
    if (auto r = usable(); !r) return r;
    if (level != depth()) return record_failure(ErrorCode::encoder_misuse);
    if (detail::slots_left(frame(level)) < slots) {
        return record_failure(level == 0 ? ErrorCode::encoder_misuse : ErrorCode::too_many_items);
    }
    return {};
}

// The handle still names the container at `level`: not closed, not replaced by a later one.
Result<void> Encoder::check_handle(std::size_t level, std::uint64_t serial) {
    if (auto r = usable(); !r) return r;
    if (level == 0 || level > depth() || nested_[level - 1].serial != serial) {
        return record_failure(ErrorCode::encoder_misuse);
    }
    return {};
}

Result<SfhCborEncoder*> Encoder::begin_write() {
    if (auto r = writable(target_, 1); !r) return unexpected(r.error());
    return &frame(target_).enc;
}

// Whether a string payload lies in the output's storage: the whole fixed buffer, or a container's
// current content when it exposes one. Only encode_bytes / encode_text hand caller memory to
// TinyCBOR, so only they check.
bool Encoder::overlaps_output(const void* data, std::size_t len) const noexcept {
    if (buffer_ != nullptr) return detail::ranges_overlap(buffer_, buffer_size_, data, len);
    return sink_.overlaps != nullptr && sink_.overlaps(sink_.out, data, len);
}

Result<void> Encoder::encode_uint(std::uint64_t value) {
    auto e = begin_write();
    if (!e) return unexpected(e.error());
    return item(sfh_cbor_encode_uint(*e, value));
}

Result<void> Encoder::encode_int(std::int64_t value) {
    auto e = begin_write();
    if (!e) return unexpected(e.error());
    return item(sfh_cbor_encode_int(*e, value));
}

Result<void> Encoder::encode_bool(bool value) {
    auto e = begin_write();
    if (!e) return unexpected(e.error());
    return item(sfh_cbor_encode_boolean(*e, value));
}

Result<void> Encoder::encode_null() {
    auto e = begin_write();
    if (!e) return unexpected(e.error());
    return item(sfh_cbor_encode_null(*e));
}

Result<void> Encoder::encode_undefined() {
    auto e = begin_write();
    if (!e) return unexpected(e.error());
    return item(sfh_cbor_encode_undefined(*e));
}

Result<void> Encoder::encode_text(std::string_view text) {
    auto e = begin_write();
    if (!e) return unexpected(e.error());
    // A null pointer with a non-zero size, as in encode_bytes: reported, never read.
    if (text.data() == nullptr && !text.empty()) return record_failure(ErrorCode::invalid_view);
    if (overlaps_output(text.data(), text.size())) {
        return record_failure(ErrorCode::input_overlaps_output);
    }
    if (!detail::is_valid_utf8(text)) return record_failure(ErrorCode::invalid_utf8);
    const char* data = text.empty() ? reinterpret_cast<const char*>(&kNoBytes) : text.data();
    return item(sfh_cbor_encode_text_string(*e, data, text.size()));
}

Result<void> Encoder::encode_bytes(ByteView bytes) {
    auto e = begin_write();
    if (!e) return unexpected(e.error());
    // A null pointer with a non-zero size breaks the span's precondition: reported, never read.
    if (bytes.data() == nullptr && !bytes.empty()) return record_failure(ErrorCode::invalid_view);
    if (overlaps_output(bytes.data(), bytes.size())) {
        return record_failure(ErrorCode::input_overlaps_output);
    }
    const std::uint8_t* data = bytes.empty() ? &kNoBytes : bytes.data();
    return item(sfh_cbor_encode_byte_string(*e, data, bytes.size()));
}

Result<void> Encoder::encode_tag(std::uint64_t tag) {
    auto e = begin_write();   // the tagged item needs the slot
    if (!e) return unexpected(e.error());
    auto r = engine(sfh_cbor_encode_tag(*e, tag));
    if (r) tag_pending_ = true;
    return r;
}

// A count TinyCBOR can write as a definite length: an array of SIZE_MAX means indefinite to it,
// and a map's 2n + 1 must not overflow.
bool Encoder::representable(detail::FrameKind kind, std::size_t count) noexcept {
    return kind == detail::FrameKind::array ? count != SfhCborIndefiniteLength
                                            : count <= (SfhCborIndefiniteLength - 1) / 2;
}

// Opens a container as the next item of `level`. A count that is not representable() is
// misuse. Returns the serial that identifies the new container.
Result<std::uint64_t> Encoder::open(std::size_t level, detail::FrameKind kind, std::size_t count) {
    if (auto r = writable(level, 1); !r) return unexpected(r.error());
    if (!representable(kind, count)) {
        return unexpected(record_failure(ErrorCode::encoder_misuse).error());
    }
    try {
        nested_.emplace_back();
    } catch (const std::bad_alloc&) {
        return unexpected(record_failure(ErrorCode::out_of_memory).error());
    }
    detail::Frame& child = nested_.back();
    detail::Frame& parent = frame(level);   // looked up after emplace_back, which may reallocate
    child.kind = kind;
    child.serial = next_serial_++;
    const SfhCborError error = kind == detail::FrameKind::array
                                   ? sfh_cbor_encoder_create_array(&parent.enc, &child.enc, count)
                                   : sfh_cbor_encoder_create_map(&parent.enc, &child.enc, count);
    if (error != SfhCborNoError) {
        nested_.pop_back();
        return unexpected(engine(error).error());
    }
    tag_pending_ = false;   // the container is the tagged item
    return child.serial;
}

Result<void> Encoder::close(std::size_t level, std::uint64_t serial) {
    if (auto r = check_handle(level, serial); !r) return r;
    if (level != depth()) return record_failure(ErrorCode::encoder_misuse);
    detail::Frame& child = nested_[level - 1];
    if (detail::slots_left(child) != 0) return record_failure(ErrorCode::too_few_items);
    const SfhCborError error =
        sfh_cbor_encoder_close_container(&frame(level - 1).enc, &child.enc);
    nested_.pop_back();
    return engine(error);
}

Result<ArrayEncoder> Encoder::start_array(std::size_t count) {
    auto serial = open(target_, detail::FrameKind::array, count);
    if (!serial) return unexpected(serial.error());
    return ArrayEncoder(this, depth(), *serial);
}

Result<MapEncoder> Encoder::start_map(std::size_t count) {
    auto serial = open(target_, detail::FrameKind::map, count);
    if (!serial) return unexpected(serial.error());
    return MapEncoder(this, depth(), *serial);
}

Result<std::size_t> Encoder::finish() {
    if (auto r = usable(); !r) return unexpected(r.error());
    if (in_codec_ != 0 || depth() != 0 || detail::slots_left(root_) != 0) {
        return unexpected(record_failure(ErrorCode::encoder_misuse).error());
    }
    state_ = State::finished;
    return buffer_ != nullptr ? sfh_cbor_encoder_get_buffer_size(&root_.enc, buffer_)
                              : sink_.written;
}

Result<ArrayEncoder> ArrayEncoder::start_array(std::size_t count) {
    if (encoder_ == nullptr) return fail(ErrorCode::encoder_misuse);
    if (auto r = encoder_->check_handle(level_, serial_); !r) return unexpected(r.error());
    auto serial = encoder_->open(level_, detail::FrameKind::array, count);
    if (!serial) return unexpected(serial.error());
    return ArrayEncoder(encoder_, level_ + 1, *serial);
}

Result<MapEncoder> ArrayEncoder::start_map(std::size_t count) {
    if (encoder_ == nullptr) return fail(ErrorCode::encoder_misuse);
    if (auto r = encoder_->check_handle(level_, serial_); !r) return unexpected(r.error());
    auto serial = encoder_->open(level_, detail::FrameKind::map, count);
    if (!serial) return unexpected(serial.error());
    return MapEncoder(encoder_, level_ + 1, *serial);
}

Result<void> ArrayEncoder::end() {
    if (encoder_ == nullptr) return fail(ErrorCode::encoder_misuse);
    return encoder_->close(level_, serial_);
}

Result<void> MapEncoder::begin_pair() {
    if (encoder_ == nullptr) return fail(ErrorCode::encoder_misuse);
    if (auto r = encoder_->check_handle(level_, serial_); !r) return r;
    return encoder_->writable(level_, 2);
}

Result<void> MapEncoder::end() {
    if (encoder_ == nullptr) return fail(ErrorCode::encoder_misuse);
    return encoder_->close(level_, serial_);
}

}  // namespace safeheron::cbor
