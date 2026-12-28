// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The lowest and highest value every rule table allows, taken from the readers of the tables themselves, so that the
// list of a mod's author and the checks of a mod can never be another one than the program's.
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace openmoo2::sim {

struct RuleLimit {
    std::uint32_t rows = 0, cols = 0;
    std::int32_t lowest = 0, highest = 0;
};
using RuleLimits = std::map<std::string, RuleLimit, std::less<>>;

// While one lives, every table that is read on this thread is noted in `into`; one read twice gets the narrower limits.
class RuleLimitsNote {
public:
    explicit RuleLimitsNote(RuleLimits& into) noexcept;
    ~RuleLimitsNote();
    RuleLimitsNote(const RuleLimitsNote&) = delete;
    RuleLimitsNote& operator=(const RuleLimitsNote&) = delete;

private:
    RuleLimits* before_;
};

// A number that stands outside what is allowed and was limited instead of refused.
struct KeptNumber {
    std::string where{};  // file, line and name: "leaders.rules:12: 'leaders.max_per_kind'"
    std::int32_t value = 0, lowest = 0, highest = 0, used = 0;
    bool twice = false;  // not outside a limit: a research branch that stands twice
};
// The readers tell each one they limit. False = this place was told already (some tables are read twice): nothing more
// is said about it.
[[nodiscard]] bool tell_kept(const KeptNumber& number);

// While one lives, the readers on this thread read the numbers of a game that is running or saved already. A number
// outside a limit that was narrowed later (#1983) is then limited where it is used, with a line in the log, so that
// the game still opens. Without one (a mod being checked, a new game) it is refused.
class KeptNumbers {
public:
    // `told`: gets every number that is limited meanwhile.
    explicit KeptNumbers(std::vector<KeptNumber>* told = nullptr) noexcept;
    ~KeptNumbers();
    KeptNumbers(const KeptNumbers&) = delete;
    KeptNumbers& operator=(const KeptNumbers&) = delete;

private:
    bool before_;
    std::vector<KeptNumber>* told_before_;
};
[[nodiscard]] bool reading_kept_numbers() noexcept;

}  // namespace openmoo2::sim
