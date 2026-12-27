// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A table of fixed-size records kept as bytes, with typed little-endian accessors. The economy works on the same byte
// layout as the original's save (docs/re/economy.md), so a pass can be compared byte for byte with the model and the
// original. Reads outside the table give 0 and writes outside are dropped, each counted in faults(): a damaged save
// must never cause undefined behaviour. Offsets are not limited to one record (the original reads past the end of a
// record into the next one, too).
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "openmoo2/sim/empire_fields.hpp"

namespace openmoo2::sim {

// A table of fixed-size little-endian records in the original's layout; out-of-range reads give 0 and are counted.
class RecordTable {
public:
    RecordTable() = default;
    RecordTable(int record_size, int count)
        : size_(record_size),
          count_(count),
          wide_(wide::is_record(static_cast<std::size_t>(record_size))),
          data_(static_cast<std::size_t>(record_size) * static_cast<std::size_t>(count), 0) {}

    // Makes room for at least `count` records; the new ones are empty, the others stay.
    void grow(int count) {
        if (count > count_) {
            count_ = count;
            data_.resize(static_cast<std::size_t>(size_) * static_cast<std::size_t>(count), 0);
        }
    }

    // Shape, the fault count and the raw bytes.
    [[nodiscard]] int record_size() const noexcept { return size_; }
    [[nodiscard]] int count() const noexcept { return count_; }
    [[nodiscard]] std::uint32_t faults() const noexcept { return faults_; }
    [[nodiscard]] std::vector<std::uint8_t>& bytes() noexcept { return data_; }
    [[nodiscard]] const std::vector<std::uint8_t>& bytes() const noexcept { return data_; }
    [[nodiscard]] std::span<const std::uint8_t> record(int i) const noexcept {
        if (i < 0 || i >= count_) {
            return {};
        }
        return {data_.data() + static_cast<std::size_t>(i) * static_cast<std::size_t>(size_),
                static_cast<std::size_t>(size_)};
    }

    // Reads of record i at offset o: unsigned and signed, 8, 16 and 32 bits.
    [[nodiscard]] int u8(int i, int o) const noexcept { return static_cast<int>(rd(i, o, 1)); }
    [[nodiscard]] int i8(int i, int o) const noexcept { return static_cast<std::int8_t>(rd(i, o, 1)); }
    [[nodiscard]] int u16(int i, int o) const noexcept { return static_cast<int>(rd(i, o, 2)); }
    [[nodiscard]] int i16(int i, int o) const noexcept { return static_cast<std::int16_t>(rd(i, o, 2)); }
    [[nodiscard]] std::uint32_t u32(int i, int o) const noexcept { return rd(i, o, 4); }

    // Writes, cut to the width.
    void w8(int i, int o, std::int64_t v) noexcept { wr(i, o, 1, static_cast<std::uint32_t>(v)); }
    void w16(int i, int o, std::int64_t v) noexcept { wr(i, o, 2, static_cast<std::uint32_t>(v)); }
    void w32(int i, int o, std::int64_t v) noexcept { wr(i, o, 4, static_cast<std::uint32_t>(v)); }

    // ---- marks: numbers of a campaign beside the records (campaign_marks.hpp) ----
    // Not a part of the original's layout and never in its bytes; empty without a campaign. They go with the table.
    [[nodiscard]] std::uint32_t mark(int k) const noexcept {
        return k >= 0 && static_cast<std::size_t>(k) < marks_.size() ? marks_[static_cast<std::size_t>(k)] : 0U;
    }
    void set_mark(int k, std::uint32_t v) {
        if (k < 0 || (v == 0 && static_cast<std::size_t>(k) >= marks_.size())) {
            return;
        }
        if (static_cast<std::size_t>(k) >= marks_.size()) {
            marks_.resize(static_cast<std::size_t>(k) + 1, 0U);
        }
        marks_[static_cast<std::size_t>(k)] = v;
    }
    [[nodiscard]] const std::vector<std::uint32_t>& marks() const noexcept { return marks_; }
    void set_marks(std::vector<std::uint32_t> marks) noexcept { marks_ = std::move(marks); }

    // ---- fields with one entry per empire (empire_fields.hpp) ----
    // Entry `e` of the array at offset `o` of record i. Up to 8 empires and in a record of the original's size this is
    // the plain place o + e * size, also for a number that is no empire, as in the original.
    [[nodiscard]] int u8_of(int i, int o, int e) const noexcept { return u8(i, entry(o, 1, e)); }
    [[nodiscard]] int i8_of(int i, int o, int e) const noexcept { return i8(i, entry(o, 1, e)); }
    [[nodiscard]] int u16_of(int i, int o, int e) const noexcept { return u16(i, entry(o, 2, e)); }
    [[nodiscard]] int i16_of(int i, int o, int e) const noexcept { return i16(i, entry(o, 2, e)); }
    [[nodiscard]] std::uint32_t u32_of(int i, int o, int e) const noexcept { return u32(i, entry(o, 4, e)); }
    void w8_of(int i, int o, int e, std::int64_t v) noexcept { w8(i, entry(o, 1, e), v); }
    void w16_of(int i, int o, int e, std::int64_t v) noexcept { w16(i, entry(o, 2, e), v); }
    void w32_of(int i, int o, int e, std::int64_t v) noexcept { w32(i, entry(o, 4, e), v); }

    // The mask at offset `o` with one bit per empire; bits above the record's empires are cut off when written.
    [[nodiscard]] int mask(int i, int o) const noexcept {
        return wide_ ? u8(i, o) | (u8(i, wide::mask_offset(size_, o)) << 8) : u8(i, o);
    }
    // Whether the bit of `e` is set; a number that is no empire (-1, 0xFF) has none.
    [[nodiscard]] bool mask_has(int i, int o, int e) const noexcept {
        return ((static_cast<unsigned>(mask(i, o)) >> (static_cast<unsigned>(e) & 31U)) & 1U) != 0;
    }
    void set_mask(int i, int o, int bits) noexcept {
        w8(i, o, bits);
        if (wide_) {
            w8(i, wide::mask_offset(size_, o), bits >> 8);
        }
    }
    // Sets / clears the bits of `bits` in a mask.
    void add_to_mask(int i, int o, int bits) noexcept { set_mask(i, o, mask(i, o) | bits); }
    void remove_from_mask(int i, int o, int bits) noexcept { set_mask(i, o, mask(i, o) & ~bits); }

    // Mask number `e` of the star's array of masks (wide::kStarMaskArray).
    [[nodiscard]] int star_mask_of(int i, int e) const noexcept {
        if (!wide_) {
            return u8(i, wide::kStarMaskArray + e);
        }
        return e >= wide::kOld ? u16(i, mask_entry(e))
                               : u8(i, wide::kStarMaskArray + e) | (u8(i, wide::kStarMaskArrayAt + e) << 8);
    }
    void set_star_mask_of(int i, int e, int bits) noexcept {
        if (wide_ && e >= wide::kOld) {
            w16(i, mask_entry(e), bits);
            return;
        }
        w8(i, wide::kStarMaskArray + e, bits);
        if (wide_) {
            w8(i, wide::kStarMaskArrayAt + e, bits >> 8);
        }
    }

private:
    // Offset of entry `e` in the array at `o`.
    [[nodiscard]] int entry(int o, int n, int e) const noexcept {
        if (e < wide::kOld || !wide_) [[likely]] {
            return o + e * n;
        }
        return wide::entry_offset(size_, o, n, e);
    }
    // Offset of mask `e` (8 or more) of the star's array of masks.
    [[nodiscard]] static int mask_entry(int e) noexcept {
        return e < wide::kSlots ? wide::kStarMaskArrayAt + wide::kOld + 2 * (e - wide::kOld) : wide::kNowhere;
    }
    // Position of byte `o` of record `i`, or -1 outside the table.
    [[nodiscard]] std::int64_t pos(int i, int o, int n) const noexcept {
        const std::int64_t p = static_cast<std::int64_t>(i) * size_ + o;
        if (p < 0 || p + n > static_cast<std::int64_t>(data_.size())) {
            return -1;
        }
        return p;
    }
    [[nodiscard]] std::uint32_t rd(int i, int o, int n) const noexcept {
        const std::int64_t p = pos(i, o, n);
        if (p < 0) {
            ++faults_;
            return 0;
        }
        std::uint32_t v = 0;
        for (int k = n - 1; k >= 0; --k) {
            v = (v << 8) | data_[static_cast<std::size_t>(p + k)];
        }
        return v;
    }
    void wr(int i, int o, int n, std::uint32_t v) noexcept {
        const std::int64_t p = pos(i, o, n);
        if (p < 0) {
            ++faults_;
            return;
        }
        for (int k = 0; k < n; ++k) {
            data_[static_cast<std::size_t>(p + k)] = static_cast<std::uint8_t>(v >> (8 * k));
        }
    }

    int size_ = 0;
    int count_ = 0;
    bool wide_ = false;  // records for 13 empires
    std::vector<std::uint8_t> data_{};
    std::vector<std::uint32_t> marks_{};
    mutable std::uint32_t faults_ = 0;
};

}  // namespace openmoo2::sim
