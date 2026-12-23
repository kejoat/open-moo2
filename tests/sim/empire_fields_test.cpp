// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fields with an entry or a bit per empire (#434): in a record of the original's size every access is the
// original's plain offset, in a record for 13 empires each empire has bytes and bits of its own.
#include "openmoo2/sim/empire_fields.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/record_table.hpp"

using namespace openmoo2::sim;

namespace {

// Writes `v` into entry `e` of a field of record 1, and reads it.
void write_entry(RecordTable& t, const wide::Array& a, int e, std::int64_t v) {
    if (a.size == 1) {
        t.w8_of(1, a.offset, e, v);
    } else if (a.size == 2) {
        t.w16_of(1, a.offset, e, v);
    } else {
        t.w32_of(1, a.offset, e, v);
    }
}
std::uint32_t read_entry(const RecordTable& t, const wide::Array& a, int e) {
    return a.size == 1   ? static_cast<std::uint32_t>(t.u8_of(1, a.offset, e))
           : a.size == 2 ? static_cast<std::uint32_t>(t.u16_of(1, a.offset, e))
                         : t.u32_of(1, a.offset, e);
}

// Every entry and every bit of a kind of wide record: writes them one by one; `used` counts the writers of each bit.
void check_wide(int old_size, int new_size, std::span<const wide::Array> arrays, std::span<const int> masks,
                bool star) {
    std::vector<int> used(static_cast<std::size_t>(new_size) * 8, 0);
    const auto count = [&](const RecordTable& t) {
        int bits = 0;
        int neighbours = 0;
        for (int b = 0; b < new_size * 8; ++b) {
            if (((t.u8(1, b / 8) >> (b % 8)) & 1) != 0) {
                ++used[static_cast<std::size_t>(b)];
                ++bits;
            }
            neighbours += t.u8(0, b / 8) + t.u8(2, b / 8);
        }
        CHECK(neighbours == 0);
        CHECK(t.faults() == 0);
        return bits;
    };
    for (const wide::Array& a : arrays) {
        for (int e = 0; e < a.entries; ++e) {
            INFO("array " << a.offset << " entry " << e);
            RecordTable t(new_size, 3);
            write_entry(t, a, e, -1);
            CHECK(count(t) == 8 * a.size);
            CHECK(read_entry(t, a, e) == (a.size == 4 ? 0xFFFFFFFFU : (1U << (8 * a.size)) - 1U));
        }
    }
    for (const int m : masks) {
        for (int e = 0; e < wide::kSlots; ++e) {
            INFO("mask " << m << " empire " << e);
            RecordTable t(new_size, 3);
            t.add_to_mask(1, m, 1 << e);
            CHECK(count(t) == 1);
            for (int k = 0; k < wide::kSlots; ++k) {
                CHECK(t.mask_has(1, m, k) == (k == e));
            }
            t.remove_from_mask(1, m, 1 << e);
            CHECK(t.mask(1, m) == 0);
        }
    }
    for (int row = 0; star && row < wide::kSlots; ++row) {
        for (int e = 0; e < wide::kSlots; ++e) {
            RecordTable t(new_size, 3);
            t.set_star_mask_of(1, row, 1 << e);
            CHECK(count(t) == 1);
            CHECK(t.star_mask_of(1, row) == 1 << e);
        }
    }
    // Nobody shares a bit, and the extension has no gap.
    int shared = 0;
    for (const int n : used) {
        shared += n > 1 ? 1 : 0;
    }
    CHECK(shared == 0);
    int whole = 0;
    for (int byte = old_size; byte < new_size; ++byte) {
        whole += used[static_cast<std::size_t>(byte) * 8];
    }
    CHECK(whole == new_size - old_size);
}

}  // namespace

TEST_CASE("empire fields: the sizes of the wide records", "[sim][empires]") {
    CHECK(wide::kOldStar == kStarRecord);
    CHECK(wide::kOldPlayer == kPlayerRecord);
    CHECK(wide::kOldColony == kColonyRecord);
    CHECK(wide::kStar == kStarRecord + 57);
    CHECK(wide::kPlayer == kPlayerRecord + 487);
    CHECK(wide::kColony == kColonyRecord + 30);
}

TEST_CASE("empire fields: a record of the original's size is read and written at the plain offsets", "[sim][empires]") {
    RecordTable t(kPlayerRecord, 3);
    for (std::size_t i = 0; i < t.bytes().size(); ++i) {
        t.bytes()[i] = static_cast<std::uint8_t>((i * 37 + i / 251) & 0xFF);
    }
    for (int e = -2; e < 20; ++e) {  // numbers that are no empire read the neighbours, as the original does
        INFO("entry " << e);
        CHECK(t.u8_of(1, 0x627, e) == t.u8(1, 0x627 + e));
        CHECK(t.i8_of(1, 0x627, e) == t.i8(1, 0x627 + e));
        CHECK(t.u16_of(1, 0x63F, e) == t.u16(1, 0x63F + 2 * e));
        CHECK(t.i16_of(1, 0x63F, e) == t.i16(1, 0x63F + 2 * e));
        CHECK(t.u32_of(1, 0x5EC, e) == t.u32(1, 0x5EC + 4 * e));
        if (e >= 0) {
            CHECK(empire_u8(t.record(1), 0x627, static_cast<std::size_t>(e)) == t.u8_of(1, 0x627, e));
            CHECK(empire_u16(t.record(1), 0x63F, static_cast<std::size_t>(e)) == t.u16_of(1, 0x63F, e));
        }
    }
    CHECK(t.mask(1, 0xE60) == t.u8(1, 0xE60));
    t.set_mask(1, 0xE60, 0x1FA5);
    CHECK(t.u8(1, 0xE60) == 0xA5);
    CHECK(empire_mask(t.record(1), 0xE60) == 0xA5);
    CHECK(t.mask_has(1, 0xE60, 7));
    CHECK_FALSE(t.mask_has(1, 0xE60, -1));
    CHECK_FALSE(t.mask_has(1, 0xE60, 0xFF));
    RecordTable stars(kStarRecord, 2);
    stars.set_star_mask_of(0, 7, 0x81);
    CHECK(stars.u8(0, wide::kStarMaskArray + 7) == 0x81);
}

TEST_CASE("empire fields: with 13 empires every empire writes only its own bytes and bits", "[sim][empires]") {
    check_wide(wide::kOldStar, wide::kStar, wide::kStarArrays, wide::kStarMasks, true);
    check_wide(wide::kOldPlayer, wide::kPlayer, wide::kPlayerArrays, wide::kPlayerMasks, false);
    check_wide(wide::kOldColony, wide::kColony, wide::kColonyArrays, {}, false);
}

TEST_CASE("empire fields: the functions for a record kept as bytes find the same places", "[sim][empires]") {
    RecordTable t(wide::kStar, 1);
    for (std::size_t i = 0; i < t.bytes().size(); ++i) {
        t.bytes()[i] = static_cast<std::uint8_t>((i * 91 + 7) & 0xFF);
    }
    for (int e = 0; e < wide::kSlots; ++e) {
        const auto n = static_cast<std::size_t>(e);
        CHECK(empire_u8(t.bytes(), 0x67, n) == t.u8_of(0, 0x67, e));
        CHECK(empire_u16(t.bytes(), 0x54, n) == t.u16_of(0, 0x54, e));
        CHECK(empire_mask_has(t.bytes(), 0x33, n) == t.mask_has(0, 0x33, e));
        set_empire_u8(t.bytes(), 0x17, n, static_cast<std::uint8_t>(100 + e));
        CHECK(t.u8_of(0, 0x17, e) == 100 + e);
    }
    CHECK(empire_mask(t.bytes(), 0x33) == t.mask(0, 0x33));
    set_empire_mask(t.bytes(), 0x33, 0x1234);
    CHECK(t.mask(0, 0x33) == 0x1234);
}

TEST_CASE("empire fields: an entry without a place reads 0 and writes nothing", "[sim][empires]") {
    RecordTable t(wide::kPlayer, 2);
    t.w8_of(0, 0x627, 13, 5);  // no empire
    t.w8_of(0, 0x628, 9, 5);   // no field
    t.w16_of(0, 0x627, 9, 5);  // another size
    CHECK(t.u8_of(0, 0x627, 24) == 0);
    CHECK(t.faults() == 4);
    int sum = 0;
    for (const std::uint8_t b : t.bytes()) {
        sum += b;
    }
    CHECK(sum == 0);
}
