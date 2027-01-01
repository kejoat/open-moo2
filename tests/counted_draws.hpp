// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A source of draws for tests (sim::DrawSource): made-up numbers that are the same in every run, and it keeps them.
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include "openmoo2/sim/rng.hpp"

namespace openmoo2::test {

class CountedDraws final : public sim::DrawSource {
public:
    static constexpr std::size_t kNever = std::numeric_limits<std::size_t>::max();

    // `others_from`: from this draw on other numbers than a source with the same start gives.
    explicit CountedDraws(std::uint32_t start, std::size_t others_from = kNever)
        : same_(start), others_(~start), others_from_(others_from) {}

    [[nodiscard]] std::uint32_t next() noexcept override {
        const auto same = static_cast<std::uint32_t>(same_());
        const auto other = static_cast<std::uint32_t>(others_());
        given_.push_back(given_.size() < others_from_ ? same : other);
        return given_.back();
    }
    [[nodiscard]] const std::vector<std::uint32_t>& given() const noexcept { return given_; }

private:
    std::mt19937 same_, others_;
    std::size_t others_from_;
    std::vector<std::uint32_t> given_{};
};

}  // namespace openmoo2::test
