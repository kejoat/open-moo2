// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The rule options of ADR 0006 (issues #165, #156, docs/design/rule-options.md): named switches for fixes of
// unintended bugs (`fix.<area>.<name>`, Classic and Remake) and for rule changes and enhancements (`opt.<area>.<name>`,
// Remake only). All are off by default; "off" is exactly the original 1.31 behaviour. The set is chosen before a game
// starts and stored in the save sidecar. Pure data and rules, no I/O.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::sim {

// Classic or Remake; a bug fix or an optional rule change.
enum class RuleMode : std::uint8_t { classic, remake };
enum class RuleOptionKind : std::uint8_t { fix, opt };

// One entry of the list of fixes and options.
struct RuleOptionDef {
    std::string_view id;  // "fix.<area>.<name>" or "opt.<area>.<name>": [a-z0-9-] words, one dot between the parts
    RuleOptionKind kind = RuleOptionKind::fix;
    // Classic "Recommended" = every implemented fix with this flag (fixes that do not change the gameplay). Remake
    // "Recommended" = every implemented fix that is not held back (below) plus every implemented option with this flag.
    // Game-setup switches such as the map generator options (`opt.galaxy.*`) are not flagged:
    // they change what a game is about, so they are off unless the player chooses them.
    bool recommended = false;
    // False = a stub: the Classic behaviour it changes is not verified or the rule is not written yet. A stub is listed
    // (greyed out in the Rules window) but refuses to be enabled and is in no preset.
    bool implemented = false;
    std::string_view name_en;
    std::string_view name_de;
    std::string_view help_en;  // what the original 1.31 does and what the option changes
    std::string_view help_de;
    // The Remake always did so before there was a switch: it was made because Classic got the original's way. A game of
    // the Remake that does not know the switch yet has it on (sim/remembered_rules.hpp, #1030).
    bool remake_always = false;
};

// Both sides of a tactical battle act in one turn, in falling initiative (#228). The original keeps this with the
// player's settings, and so does Classic; in the Remake it is a rule of the game (#940).
inline constexpr std::string_view kShipInitiativeRule = "opt.combat.ship_initiative";

// The built-in registry, sorted by id.
[[nodiscard]] std::span<const RuleOptionDef> rule_option_registry() noexcept;
[[nodiscard]] const RuleOptionDef* find_rule_option(std::span<const RuleOptionDef> registry,
                                                    std::string_view id) noexcept;

// A repair of something that only Classic does (#1233): the Remake does not offer it. Older settings, saves,
// recordings and campaigns of the Remake may name it: it is left out there, and nobody is told.
[[nodiscard]] bool classic_only(std::string_view id) noexcept;

// Repairs without which two programs would not play the same game: every game in a network needs them (S51).
[[nodiscard]] std::span<const std::string_view> network_needs() noexcept;

// A fix that is in no "Recommended" for now, although it works: the reason stands in the list in rule_options.cpp.
[[nodiscard]] bool held_back(std::string_view id) noexcept;

// A rule with more than two ways (#756): one way is the original's, with no option on; each other way is an option of
// its own, and they exclude each other. The rules window shows one line for all of them. The settings of the galaxy
// work the same way (galaxy_settings.hpp).
struct RuleChoice {
    struct Way {
        std::string_view id;  // empty = the original's way
        std::string_view name_en;
        std::string_view name_de;
    };
    std::string_view name_en;
    std::string_view name_de;
    std::string_view help_en;
    std::string_view help_de;
    std::span<const Way> ways;  // the original's first, then the one whose option stands for the line
};
[[nodiscard]] std::span<const RuleChoice> rule_choices() noexcept;
[[nodiscard]] const RuleChoice* rule_choice_of(std::string_view id) noexcept;  // null: an ordinary switch
// Stands on a line of its own wherever rules are listed or counted: every ordinary option, the first one of a rule with
// more than two ways and the first one of a setting of the galaxy.
[[nodiscard]] bool has_rule_line(const RuleOptionDef& def) noexcept;
// The way a list of enabled ids chooses, and the change to another one; the list stays sorted.
[[nodiscard]] std::size_t rule_choice_way(const RuleChoice& choice, const std::vector<std::string>& enabled) noexcept;
void set_rule_choice(std::vector<std::string>& enabled, const RuleChoice& choice, std::size_t way);
// Two options that cannot be on together: ways of one choice or steps of one setting of the galaxy.
[[nodiscard]] bool exclude_each_other(std::string_view a, std::string_view b) noexcept;

// Classic offers fixes only; the Remake offers rule changes and the fixes that are not for Classic only.
[[nodiscard]] bool available_in(const RuleOptionDef& def, RuleMode mode) noexcept;
// Offered in the mode and implemented: what a preset may switch on and the player may enable.
[[nodiscard]] bool selectable_in(const RuleOptionDef& def, RuleMode mode) noexcept;

// Classic: none / all / recommended. Remake: none / recommended / custom ("all" is not offered there). `custom` is any
// other set.
enum class RulePreset : std::uint8_t { none, all, recommended, custom };
[[nodiscard]] std::string_view to_string(RulePreset preset) noexcept;
[[nodiscard]] constexpr RulePreset default_preset(RuleMode) noexcept {
    return RulePreset::recommended;
}

// The ids a preset switches on, sorted. `custom` gives the empty set (the caller keeps its own list).
[[nodiscard]] std::vector<std::string> preset_options(std::span<const RuleOptionDef> registry, RuleMode mode,
                                                      RulePreset preset);
// The preset a sorted id list equals (none for the empty list, else all, recommended or custom; `all` wins over
// `recommended` only if they differ).
[[nodiscard]] RulePreset detect_preset(std::span<const RuleOptionDef> registry, RuleMode mode,
                                       const std::vector<std::string>& enabled);

// Checks a list of ids from the player, a save or a script: every id must be known, offered in the mode, implemented,
// and listed once. Returns it sorted. Errors name the id and the reason.
[[nodiscard]] Expected<std::vector<std::string>, std::string> validate_rule_options(
    std::span<const RuleOptionDef> registry, RuleMode mode, std::vector<std::string> enabled);

// A remembered choice for the next game (#194): keeps the ids that are selectable in `mode` (known, offered,
// implemented), sorted and without duplicates; drops the others (an option that was removed, became a stub or belongs
// to the other mode) and counts them in `dropped`.
[[nodiscard]] std::vector<std::string> sanitize_rule_options(std::span<const RuleOptionDef> registry, RuleMode mode,
                                                             std::vector<std::string> remembered,
                                                             std::size_t* dropped = nullptr);

// "modified rules": any option on. With none on, the game has exactly the vanilla rule set (its hash is the
// Classic rule set hash: options change no table, they are in the sidecar's option list).
[[nodiscard]] inline bool rules_modified(const std::vector<std::string>& enabled) noexcept {
    return !enabled.empty();
}

// Registry sanity (used by the tests): sorted and unique ids, id syntax matches the kind, all four texts present.
// Returns the first problem or an empty string.
[[nodiscard]] std::string check_registry(std::span<const RuleOptionDef> registry);

}  // namespace openmoo2::sim
