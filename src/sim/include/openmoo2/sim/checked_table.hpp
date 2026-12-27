// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tables the computer players work with inside a turn (AiData, AiFleetData and what the fleet planner notes). Their
// places are worked out from numbers of the game's records, so, as in RecordTable, a place outside the table reads 0
// and a value written there is dropped: a damaged save must never cause undefined behaviour (#1561). In a sound game
// every place is inside.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace openmoo2::sim {

// A list of numbers of a fixed size whose every access is checked.
template <class T>
class CheckedTable {
public:
    CheckedTable() = default;
    explicit CheckedTable(std::size_t count, T value = {}) : data_(count, value) {}
    CheckedTable(std::vector<T> values) noexcept : data_(std::move(values)) {}  // the same numbers, checked from now on

    [[nodiscard]] std::size_t size() const noexcept { return data_.size(); }
    [[nodiscard]] bool empty() const noexcept { return data_.empty(); }
    void assign(std::size_t count, T value) { data_.assign(count, value); }
    void fill(T value) noexcept { std::ranges::fill(data_, value); }

    // The entry, or outside the table one that belongs to nobody and is 0 again at the next access.
    [[nodiscard]] T& operator[](std::size_t i) noexcept {
        if (i < data_.size()) [[likely]] {
            return data_[i];
        }
        nowhere_ = T{};
        return nowhere_;
    }
    [[nodiscard]] T operator[](std::size_t i) const noexcept {
        if (i < data_.size()) [[likely]] {
            return data_[i];
        }
        return T{};
    }
    // The place of `count` entries from `i` on with one check for all of them; null when they are not all inside.
    [[nodiscard]] const T* run(std::size_t i, std::size_t count) const noexcept {
        return count <= data_.size() && i <= data_.size() - count ? data_.data() + i : nullptr;
    }
    [[nodiscard]] T* run(std::size_t i, std::size_t count) noexcept {
        return count <= data_.size() && i <= data_.size() - count ? data_.data() + i : nullptr;
    }

    // All entries, to look through, to copy or to compare; an index into them is not checked.
    [[nodiscard]] const std::vector<T>& values() const noexcept { return data_; }
    [[nodiscard]] auto begin() const noexcept { return data_.begin(); }
    [[nodiscard]] auto end() const noexcept { return data_.end(); }
    [[nodiscard]] auto begin() noexcept { return data_.begin(); }
    [[nodiscard]] auto end() noexcept { return data_.end(); }

    friend bool operator==(const CheckedTable& a, const CheckedTable& b) noexcept { return a.data_ == b.data_; }

private:
    std::vector<T> data_{};
    T nowhere_{};
};

using ByteTable = CheckedTable<std::uint8_t>;
using WordTable = CheckedTable<std::uint16_t>;

}  // namespace openmoo2::sim
