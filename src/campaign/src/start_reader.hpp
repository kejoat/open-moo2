// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Reads what a campaign leaves open at its start (docs/design/campaign-start.md, #994; not part of the public
// interface): the forms of an option, the own race, the rules, and the two conditions that ask for the answers. Which
// members an object may have the reader of the whole file checks (reader.cpp).
#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "checks.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/core/json.hpp"

namespace openmoo2::campaign {

// Notes a mistake in both languages.
using TellBoth = std::function<void(std::uint32_t line, std::string english, std::string german)>;
// Reports every member of an object that is not in the list.
using OnlyThese = std::function<void(const JsonValue& v, What what, std::initializer_list<std::string_view> known)>;

class StartReader {
public:
    // `saved` = the files of a saved game (FilesFrom).
    StartReader(TellBoth tell, OnlyThese only, bool saved)
        : tell_(std::move(tell)), only_(std::move(only)), saved_(saved) {}

    // An option in one of its forms: a value, a list, { "from", "to" }, "ask".
    void option(const JsonValue& v, StartOption option, Open& out) const;
    void own_race(const JsonValue& v, OwnRace& out) const;
    // "levels" of the difficulty.
    void levels(const JsonValue& v, std::array<bool, kLevels>& out) const;
    // "open" of the rules.
    void rules(const JsonValue& v, StartRules& out) const;
    // The fields of the conditions "chosen" and "race_pick".
    void chosen(const JsonValue& v, Condition& out) const;
    void race_pick(const JsonValue& v, Condition& out) const;
    // Whether a field of a map says "as_chosen".
    [[nodiscard]] static bool as_chosen(const JsonValue& v) noexcept {
        return v.is_string() && v.string == "as_chosen";
    }

private:
    [[nodiscard]] std::optional<int> value(const JsonValue& v, StartOption option, bool taken = false) const;
    void range(const JsonValue& v, StartOption option, Open& out) const;
    void pick_options(const JsonValue& v, Condition& out) const;
    [[nodiscard]] int whole(const JsonValue& v, std::string_view name, int low, int high) const;
    // The items of a list with `least` to `most` entries; empty after a mistake.
    [[nodiscard]] std::span<const JsonValue> list(const JsonValue& v, std::string_view name, std::size_t least,
                                                  std::size_t most) const;
    TellBoth tell_;
    OnlyThese only_;
    bool saved_;
};

}  // namespace openmoo2::campaign
