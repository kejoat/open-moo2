// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The bytes of one record of a save. A game with up to 8 empires has records of the original's size; a game with 13 has
// "wide" ones, the same bytes with an extension at the end (sim/empire_fields.hpp, docs/design/more-empires.md). The
// size tells which of the two it is, as in the tables of the simulation.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace openmoo2::save {

template <std::size_t Original, std::size_t Wide>
class RecordBytes {
public:
    static_assert(Original < Wide);
    static constexpr std::size_t kOriginal = Original, kWide = Wide;

    [[nodiscard]] bool wide() const noexcept { return wide_; }
    // To the wide record with an empty (0) extension, or back to the original's, which drops the extension.
    void set_wide(bool wide) noexcept {
        wide_ = wide;
        std::fill(bytes_.begin() + static_cast<std::ptrdiff_t>(Original), bytes_.end(), std::uint8_t{0});
    }

    [[nodiscard]] std::size_t size() const noexcept { return wide_ ? Wide : Original; }
    [[nodiscard]] std::uint8_t* data() noexcept { return bytes_.data(); }
    [[nodiscard]] const std::uint8_t* data() const noexcept { return bytes_.data(); }
    [[nodiscard]] std::uint8_t& operator[](std::size_t i) noexcept { return bytes_[i]; }
    [[nodiscard]] const std::uint8_t& operator[](std::size_t i) const noexcept { return bytes_[i]; }
    // Checked against the room of a wide record; for the tests.
    [[nodiscard]] std::uint8_t& at(std::size_t i) { return bytes_.at(i); }
    [[nodiscard]] const std::uint8_t& at(std::size_t i) const { return bytes_.at(i); }
    [[nodiscard]] auto begin() noexcept { return bytes_.begin(); }
    [[nodiscard]] auto begin() const noexcept { return bytes_.begin(); }
    [[nodiscard]] auto end() noexcept { return bytes_.begin() + static_cast<std::ptrdiff_t>(size()); }
    [[nodiscard]] auto end() const noexcept { return bytes_.begin() + static_cast<std::ptrdiff_t>(size()); }
    void fill(std::uint8_t value) noexcept { std::fill(begin(), end(), value); }
    friend bool operator==(const RecordBytes&, const RecordBytes&) = default;

private:
    std::array<std::uint8_t, Wide> bytes_{};  // behind the original's size only 0 while the record is not wide
    bool wide_ = false;
};

}  // namespace openmoo2::save
