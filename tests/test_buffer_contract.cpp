// Copyright 2026 Safeheron Inc.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <cbor-codec/parse.h>
#include "hex.h"

namespace cbor = safeheron::cbor;

// PITFALLS.md §1.2: once parse() has succeeded, rewriting the buffer while views are alive is a
// contract violation with an undefined result, but never memory-unsafe. Debug builds assert
// ("input buffer modified while views were alive"); release builds fail closed: iteration ends,
// accessors return `malformed`, size() returns 0. EXPECT_DEBUG_DEATH runs its block in a child
// that must die in debug builds; in release builds it runs the block in place, together with the
// release expectations inside it.
//
// Every case parses, takes its view, and only then rewrites one byte, mostly the descriptor (first
// byte) of the item a view is positioned on, into one whose header the remaining input cannot
// hold. Where the engine steps over that item (++, begin(), tagged_value()), it re-reads the
// header without bounds checks; unguarded, it would step past the end of the vector and read
// there (seen under AddressSanitizer in a release build). The accessor cases further down would
// not read out of bounds, but must fail the same way.

namespace {

template <typename T>
void expect_malformed_at(const cbor::Result<T>& r, std::size_t offset) {
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, cbor::ErrorCode::malformed);
    EXPECT_EQ(r.error().offset, offset);
}

}  // namespace

// Cursor invariant 2, checked directly: every way of obtaining a view records the descriptor byte
// of its item, and copies carry it along. The guard is only as good as this.
TEST(BufferContract, EveryCursorRecordsItsDescriptorByte) {
    const auto head = [](const cbor::ValueView& v) { return cbor::detail::Access::cursor(v).head; };
    auto in = hex("82 c1 05 a1 01 02");   // [1(5), {1: 2}]
    const cbor::ValueView root = *cbor::parse(in);
    EXPECT_EQ(head(root), 0x82);

    auto arr = *root.as_array();
    auto it = arr.begin();
    const cbor::ValueView tag = *it;
    EXPECT_EQ(head(tag), 0xc1);
    EXPECT_EQ(head(*tag.tagged_value()), 0x05);
    ++it;
    const cbor::ValueView map = *it;
    EXPECT_EQ(head(map), 0xa1);
    const cbor::MapEntryView entry = *map.as_map()->begin();
    EXPECT_EQ(head(entry.key), 0x01);
    EXPECT_EQ(head(entry.value), 0x02);

    cbor::ValueView assigned = root;
    assigned = map;
    EXPECT_EQ(head(assigned), 0xa1);
}

// --- the iterator is on the rewritten item; ++ must not step over it ---

TEST(BufferContract, ArrayElementWidenedTo64BitHeader) {
    auto in = hex("83 01 02 03");
    auto arr = *cbor::parse(in)->as_array();
    auto it = arr.begin();
    in[1] = 0x1b;   // 1 -> uint64 header, 8 more bytes than the input has
    EXPECT_DEBUG_DEATH({ ++it; EXPECT_TRUE(it == arr.end()); }, "modified");
}

TEST(BufferContract, ArrayElementBecomesIndefiniteArray) {
    auto in = hex("83 01 02 03");
    auto arr = *cbor::parse(in)->as_array();
    auto it = arr.begin();
    in[1] = 0x9f;   // additional info 31: the engine's header arithmetic yields 128 bytes
    EXPECT_DEBUG_DEATH({ ++it; EXPECT_TRUE(it == arr.end()); }, "modified");
}

TEST(BufferContract, MapKeyBecomesIndefiniteMap) {
    auto in = hex("a2 01 02 03 04");
    auto map = *cbor::parse(in)->as_map();
    auto it = map.begin();
    in[1] = 0xbf;
    EXPECT_DEBUG_DEATH({ ++it; EXPECT_TRUE(it == map.end()); }, "modified");
}

TEST(BufferContract, TagElementWidenedTo64BitHeader) {
    auto in = hex("82 c1 05 02");   // [1(5), 2]: ++ skips the tag chain first
    auto arr = *cbor::parse(in)->as_array();
    auto it = arr.begin();
    in[1] = 0xdb;
    EXPECT_DEBUG_DEATH({ ++it; EXPECT_TRUE(it == arr.end()); }, "modified");
}

// --- the container head is rewritten; begin() must not enter it ---

TEST(BufferContract, ArrayHeadBecomesIndefinite) {
    auto in = hex("83 01 02 03");
    auto arr = *cbor::parse(in)->as_array();
    in[0] = 0x9f;
    EXPECT_DEBUG_DEATH({ EXPECT_TRUE(arr.begin() == arr.end()); }, "modified");
}

TEST(BufferContract, ArrayHeadWidenedTo64BitHeader) {
    auto in = hex("83 01 02 03");
    auto arr = *cbor::parse(in)->as_array();
    in[0] = 0x1b;
    EXPECT_DEBUG_DEATH({ EXPECT_TRUE(arr.begin() == arr.end()); }, "modified");
}

TEST(BufferContract, MapHeadBecomesIndefinite) {
    auto in = hex("a2 01 02 03 04");
    auto map = *cbor::parse(in)->as_map();
    in[0] = 0xbf;
    EXPECT_DEBUG_DEATH({ EXPECT_TRUE(map.begin() == map.end()); }, "modified");
}

// --- accessors on the rewritten item ---
// tagged_value() steps over the tag's header. The others read nothing past the header the engine
// originally parsed (a 4-byte value or count is re-read with its original width), so
// unguarded they return a value instead of failing.

TEST(BufferContract, TaggedValueOfWidenedTag) {
    auto in = hex("c1 1a 00 00 00 01");   // 1(1)
    auto v = *cbor::parse(in);
    in[0] = 0xdb;
    EXPECT_DEBUG_DEATH({ expect_malformed_at(v.tagged_value(), 0); }, "modified");
}

TEST(BufferContract, IntegerWidened) {
    auto in = hex("1a 00 00 00 01");
    auto v = *cbor::parse(in);
    in[0] = 0x1b;
    EXPECT_DEBUG_DEATH({ expect_malformed_at(v.as_uint(), 0); }, "modified");
}

TEST(BufferContract, ArrayLengthWidened) {
    auto in = hex("9a 00 00 00 03 01 02 03");   // [1, 2, 3], the count in 4 bytes
    auto arr = *cbor::parse(in)->as_array();
    in[0] = 0x9b;
    EXPECT_DEBUG_DEATH({ EXPECT_EQ(arr.size(), 0u); }, "modified");
}

TEST(BufferContract, EveryOtherAccessorChecksTheDescriptor) {
    auto i = hex("1a 00 00 00 01");
    auto iv = *cbor::parse(i);
    i[0] = 0x1b;
    EXPECT_DEBUG_DEATH({ expect_malformed_at(iv.as_int(), 0); }, "modified");

    auto t = hex("c1 00");
    auto tv = *cbor::parse(t);
    t[0] = 0xd8;
    EXPECT_DEBUG_DEATH({ expect_malformed_at(tv.tag(), 0); }, "modified");

    auto b = hex("f5");
    auto bv = *cbor::parse(b);
    b[0] = 0xf4;
    EXPECT_DEBUG_DEATH({ expect_malformed_at(bv.as_bool(), 0); }, "modified");

    auto s = hex("61 61");
    auto sv = *cbor::parse(s);
    s[0] = 0x7b;
    EXPECT_DEBUG_DEATH({ expect_malformed_at(sv.as_text_view(), 0); }, "modified");

    auto y = hex("41 61");
    auto yv = *cbor::parse(y);
    y[0] = 0x5b;
    EXPECT_DEBUG_DEATH({ expect_malformed_at(yv.as_bytes_view(), 0); }, "modified");

    auto m = hex("ba 00 00 00 01 01 02");   // {1: 2}, the count in 4 bytes
    auto mv = *cbor::parse(m)->as_map();
    m[0] = 0xbb;
    EXPECT_DEBUG_DEATH({ EXPECT_EQ(mv.size(), 0u); }, "modified");
}

// --- a byte that is not the current item's descriptor ---

TEST(BufferContract, NextItemRewrittenFailsInTheEngine) {
    auto in = hex("83 01 02 03");
    auto arr = *cbor::parse(in)->as_array();
    auto it = arr.begin();
    in[2] = 0x1c;   // the next element's header becomes reserved: the engine's checked preparse fails
    EXPECT_DEBUG_DEATH({ ++it; EXPECT_TRUE(it == arr.end()); }, "modified");
}

// The key's descriptor is intact, so stepping to the value passes the guard; the engine then
// fails on the rewritten value (0x9b needs 9 bytes, 1 is left) after it has already rewritten
// parts of the cursor. That half-parsed cursor must not escape as the entry's value: its stale
// descriptor byte would equal the new one (both 0x9b), and entering it would step 9 bytes from
// offset 10 of an 11-byte buffer.
TEST(BufferContract, FailedStepLeavesNoHalfParsedCursor) {
    auto in = hex("a1 9b 00 00 00 00 00 00 00 00 05");   // {[]: 5}, the key's count in 8 bytes
    auto map = *cbor::parse(in)->as_map();
    auto it = map.begin();
    in[10] = 0x9b;
    EXPECT_DEBUG_DEATH({
        const cbor::ValueView value = (*it).value;
        if (auto inner = value.as_array()) {
            for (auto item : *inner) (void)item;   // must stay inside the buffer
        }
    }, "modified");
}

// Rewriting an indefinite-length array element at offset 2 from 0x9f (indefinite) to 0x9b
// (8-byte length). The iterator is positioned at element 1 (offset 2). Advancing detects the
// modification and fails closed: iteration ends.
TEST(BufferContract, RewrittenIndefiniteElementFailsClosed) {
    auto in = hex("83 01 9f 01 ff 03");   // [1, [_ 1], 3]
    auto arr = *cbor::parse(in)->as_array();
    auto it = arr.begin();
    ++it;  // now at offset 2, the indefinite array 0x9f
    in[2] = 0x9b;
    EXPECT_DEBUG_DEATH({ ++it; EXPECT_TRUE(it == arr.end()); }, "modified");
}
