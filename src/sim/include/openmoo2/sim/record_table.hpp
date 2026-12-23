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
#include <vector>

namespace openmoo2::sim {

// A table of fixed-size little-endian records in the original's layout; out-of-range reads give 0 and are counted.
class RecordTable {
public:
    RecordTable() = default;
    RecordTable(int record_size, int count)
        : size_(record_size),
          count_(count),
          data_(static_cast<std::size_t>(record_size) * static_cast<std::size_t>(count), 0) {}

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

private:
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
    std::vector<std::uint8_t> data_{};
    mutable std::uint32_t faults_ = 0;
};

}  // namespace openmoo2::sim
