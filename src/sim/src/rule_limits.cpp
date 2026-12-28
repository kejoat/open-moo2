// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Notes the limits while the rule tables are read (rule_limits.hpp).
#include "openmoo2/sim/rule_limits.hpp"

#include <algorithm>

#include "rule_read.hpp"

namespace openmoo2::sim {
namespace {
thread_local RuleLimits* noted = nullptr;
thread_local bool kept = false;
thread_local std::vector<KeptNumber>* told = nullptr;
}  // namespace

KeptNumbers::KeptNumbers(std::vector<KeptNumber>* into) noexcept : before_(kept), told_before_(told) {
    kept = true;
    told = into != nullptr ? into : told;
}
KeptNumbers::~KeptNumbers() {
    kept = before_;
    told = told_before_;
}
bool tell_kept(const KeptNumber& number) {
    if (told == nullptr) {
        return true;
    }
    if (std::ranges::find(*told, number.where, &KeptNumber::where) != told->end()) {
        return false;
    }
    told->push_back(number);
    return true;
}
bool reading_kept_numbers() noexcept {
    return kept;
}

RuleLimitsNote::RuleLimitsNote(RuleLimits& into) noexcept : before_(noted) {
    noted = &into;
}
RuleLimitsNote::~RuleLimitsNote() {
    noted = before_;
}

void rule_read::note_limit(std::string_view name, std::uint32_t rows, std::uint32_t cols, std::int32_t lo,
                           std::int32_t hi) {
    if (noted == nullptr) {
        return;
    }
    const auto [at, fresh] =
        noted->try_emplace(std::string{name}, RuleLimit{.rows = rows, .cols = cols, .lowest = lo, .highest = hi});
    if (!fresh) {
        at->second.lowest = std::max(at->second.lowest, lo);
        at->second.highest = std::min(at->second.highest, hi);
    }
}

}  // namespace openmoo2::sim
