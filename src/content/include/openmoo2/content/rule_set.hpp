// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Rule sets on disk (docs/design/rule-tables.md): data/rules/<set>/*.rules. Classic = the base set `classic-1.31`
// alone; Modern = the base plus the chosen overlay sets in order. Files are only read, never written.
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/sim/ai_rules.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/council_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/diplomacy_rules.hpp"
#include "openmoo2/sim/economy_rules.hpp"
#include "openmoo2/sim/espionage_rules.hpp"
#include "openmoo2/sim/event_rules.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/movement_rules.hpp"
#include "openmoo2/sim/new_game_rules.hpp"
#include "openmoo2/sim/picks_again.hpp"
#include "openmoo2/sim/race_rules.hpp"
#include "openmoo2/sim/research_rules.hpp"
#include "openmoo2/sim/rule_limits.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_rules.hpp"
#include "openmoo2/sim/turn_small.hpp"

namespace openmoo2::content {

inline constexpr std::string_view kClassicRuleSet = "classic-1.31";

// Reads every *.rules file of <root>/<base> (sorted by name) and applies the overlay sets <root>/<overlay> in order.
// Errors name the file, line and value.
[[nodiscard]] Expected<RuleFile, std::string> load_rule_set(const std::filesystem::path& root, std::string_view base,
                                                            const std::vector<std::string>& overlays = {});

// The galaxy generator values of a rule set (Classic when `overlays` is empty).
[[nodiscard]] Expected<sim::GalaxyRules, std::string> load_galaxy_rules(const std::filesystem::path& root,
                                                                        std::string_view base = kClassicRuleSet,
                                                                        const std::vector<std::string>& overlays = {});

// All typed rule values the program needs, from one rule set (every *.rules file is read once).
struct GameRules {
    sim::GalaxyRules galaxy{};
    sim::EconomyRules economy{};
    sim::CombatRules combat{};
    sim::TacticalRules tactical{};             // the tactical battle beyond `combat` (same files)
    sim::TacticalSetupRules tactical_setup{};  // the set-up of a tactical battle from the campaign tables
    sim::ResearchRules research{};
    sim::LeaderRules leaders{};
    sim::EventRules events{};
    sim::CouncilRules council{};
    sim::EndgameRules endgame{};
    std::string ruleset{};     // base set id ("classic-1.31")
    std::string rules_hash{};  // rule_set_hash of the resolved set, for the save sidecar
    bool own = false;          // the player's own tables, not those this program was built with (#936)
    sim::DiplomacyRules diplomacy{};
    sim::EspionageRules espionage{};
    sim::MovementRules movement{};
    sim::AiRules ai{};
    sim::TurnSmallRules turn_small{};
    sim::DesignRules design{};
    sim::NewGameRules new_game{};
    sim::RaceRules race{};
    sim::PicksAgainRules picks_again{};         // the race picks chosen again after technology #62
    std::shared_ptr<const RuleFile> numbers{};  // what these were read from: a mod changes numbers of it (#158)
};
// Whether the files of <root>/<base> are those this program was built with (names and text; line ends do not count).
[[nodiscard]] bool shipped_rule_set(const std::filesystem::path& root, std::string_view base = kClassicRuleSet);

// All rules of a set with its overlays; the error names the file or value.
[[nodiscard]] Expected<GameRules, std::string> load_game_rules(const std::filesystem::path& root,
                                                               std::string_view base = kClassicRuleSet,
                                                               const std::vector<std::string>& overlays = {});

// The same from numbers that are in memory: a set with the changes of mods. `own` and `ruleset` are the caller's.
[[nodiscard]] Expected<GameRules, std::string> game_rules_of(RuleFile numbers);

// Why a new game cannot be made of `numbers`, which are `base` with changes; empty = it can. Tables that are beyond a
// limit themselves (#2078) are limited, so what comes on top of them is, too: the game and the tool for mods ask this.
[[nodiscard]] std::string new_numbers_fault(const RuleFile& base, RuleFile numbers);

// Every table the program reads, with its shape and its lowest and highest value.
[[nodiscard]] sim::RuleLimits rule_limits(const RuleFile& numbers);

// Where the rule files are: `explicit_root` if given (--rules), else the variable OPENMOO2_RULES_DIR, else data/rules
// next to the program or in one of its parent folders (an installed package, or a build inside the source tree). The
// folder must hold the base set. Errors list every place that was tried.
[[nodiscard]] Expected<std::filesystem::path, std::string> find_rule_root(
    const std::filesystem::path& program_dir, const std::filesystem::path& explicit_root = {});

}  // namespace openmoo2::content
