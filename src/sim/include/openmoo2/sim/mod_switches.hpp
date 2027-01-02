// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The switches that mods set for a new game (#2942, docs/design/mods.md section 5, Remake only), laid over what the
// player has chosen himself. They count by lines of the Rules window: a switch, or all steps of a setting that exclude
// each other. The player's choice below stays as it was, so a mod that is gone leaves nothing behind; what he changes
// on such a line stands above the mod. Pure rules, no I/O.
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openmoo2::sim {

struct RuleOptionDef;

// Whether a mod may set the option for a new game: what the Rules window of the Remake offers.
[[nodiscard]] bool mod_may_set(const RuleOptionDef& def) noexcept;

// Every option on the line of `id`, itself included: those that cannot be on together with it.
[[nodiscard]] std::vector<std::string_view> ids_of_line(std::string_view id);

// What one mod decides about one line.
struct ModLine {
    std::string id{};    // the option it names
    bool on = false;     // false = the original's way: nothing on this line is on
    std::string mod{};   // the id of the mod
    std::string name{};  // the mod as the windows show it, UTF-8
    bool operator==(const ModLine&) const = default;
};

inline constexpr std::size_t kMostAgainst = 200;

// The lines that mods decide, over the player's own choice. Lists of ids are sorted.
class ModSwitches {
public:
    ModSwitches() = default;
    explicit ModSwitches(std::vector<ModLine> lines) : lines_(std::move(lines)) {}

    [[nodiscard]] const std::vector<ModLine>& lines() const noexcept { return lines_; }
    // The one an option stands on; null = no mod says anything about it.
    [[nodiscard]] const ModLine* line_of(std::string_view id) const noexcept;
    // Whether that line is as the mod wants it in `enabled`.
    [[nodiscard]] static bool as_wanted(const ModLine& line, const std::vector<std::string>& enabled);

    // The player takes this choice as his own (a preset, or what he had): gives what is on with the mods over it.
    std::vector<std::string> begin(std::vector<std::string> own);
    // His own choice has the original's galaxy from now on.
    void reset_galaxy();
    // The same without taking it.
    [[nodiscard]] std::vector<std::string> over(std::vector<std::string> own) const;
    // What is on without the mods: on their lines his own choice, everywhere else `enabled`.
    [[nodiscard]] std::vector<std::string> own(const std::vector<std::string>& enabled) const;

    // Where he has decided against a mod, as the settings keep it: "example.no-holes:-opt.galaxy.no_wormholes" (off),
    // "example.wide:opt.galaxy.shape_21_9" (this instead). Of `before` stays what speaks of a mod that does not decide
    // that line now, for it may come back; all together at most kMostAgainst, the oldest go first.
    [[nodiscard]] std::vector<std::string> against(const std::vector<std::string>& enabled,
                                                   const std::vector<std::string>& before = {}) const;
    // Does so again. An entry counts only while the same mod decides the line; what cannot be read or is not offered
    // any more does nothing.
    [[nodiscard]] std::vector<std::string> with_against(std::vector<std::string> enabled,
                                                        const std::vector<std::string>& against) const;

    // Such a list beside the lines, for whoever accepts: what he had decided before, also against mods that were
    // switched off meanwhile.
    void remember(std::vector<std::string> against) { remembered_ = std::move(against); }
    [[nodiscard]] const std::vector<std::string>& remembered() const noexcept { return remembered_; }

private:
    std::vector<ModLine> lines_{};
    std::vector<std::string> remembered_{};
    std::vector<std::string> ground_{};  // the player's own choice
};

}  // namespace openmoo2::sim
