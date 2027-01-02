// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The one way to the rules (#1112, docs/design/rule-options.md "One way to the rules"). The tables as they were read
// know nothing of the bug fixes and options of a game, so no screen gets them: play_rules() gives those of the running
// game with its switches on, new_game_rules() those of a game that is being set up. scripts/ci/check_game_rules.py
// refuses other ways.
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/game_list.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/galaxy_rules.hpp"
#include "openmoo2/sim/mod_switches.hpp"
#include "openmoo2/sim/new_game_rules.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/race_rules.hpp"
#include "openmoo2/sim/rule_limits.hpp"
#include "openmoo2/sim/tactical_rules.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::content {
struct GameRules;
}
namespace openmoo2::mods {
struct Mod;
}

namespace openmoo2::app {
struct Options;
struct Session;

// What a game goes by: every table of the turn with the game's switches on.
struct PlayRules : sim::TurnRules {
    sim::TacticalOptions battle{};       // the repairs of a tactical battle
    std::vector<std::string> options{};  // the ids they were made with
    bool remake = false;                 // made for the Remake (sim::use_whole_numbers)
};

// The same for a game that is being set up, with the tables only its making reads.
struct NewGameSet : PlayRules {
    sim::NewGameRules new_game{};
    sim::GalaxyRules galaxy{};
    sim::GalaxyOptions galaxy_options{};
};

// Which tables these are, for saves and recordings.
struct RulesIdentity {
    std::string ruleset{};     // base set id ("classic-1.31")
    std::string rules_hash{};  // rule_set_hash of the resolved set, with the numbers a game has changed
    bool own = false;          // the player's own tables, not those this program was built with (#936)
};

// The numbers of the rules a new game begins with instead of the program's, and the mods they come from.
struct NewGameMods {
    RuleChangeLines changes{};
    std::vector<save::RemakeMod> mods{};                       // those with a part in `changes`, in their order
    std::vector<std::shared_ptr<const mods::Mod>> scripted{};  // those with a script that may run (#2801), likewise
    std::vector<sim::ModLine> switches{};  // of the Rules window (#2942); the save has them as the player's own
    // All that count, also those of looks, as they were when the game was set up: a network game compares these,
    // whatever is switched afterwards. Unset = nobody has looked (Session::mods_on is asked).
    std::optional<std::vector<ListedPart>> listed{};
};

// The tables of the program as the session keeps them: they go in, and nobody gets them out again without the switches
// and the changed numbers of a game (RuleChangeLines, from mods or a save). Copies share the tables.
class RulesOfGame {
public:
    RulesOfGame() = default;
    // Implicit: a session is given the tables by `session.rules = tables`.
    RulesOfGame(std::shared_ptr<const content::GameRules> tables);   // NOLINT(google-explicit-constructor)
    RulesOfGame(const std::shared_ptr<content::GameRules>& tables);  // NOLINT(google-explicit-constructor)
    [[nodiscard]] explicit operator bool() const noexcept { return made_ != nullptr; }
    void reset() noexcept { made_.reset(); }

    // All need the tables (`operator bool`).
    // The program's own tables, and those with the numbers of a game.
    [[nodiscard]] const RulesIdentity& identity() const;
    [[nodiscard]] const RulesIdentity& identity(const RuleChangeLines& changes) const;
    // Why no game can go by these numbers, "" = it can. Asked before a game takes them: afterwards they must fit.
    [[nodiscard]] std::string fault(const RuleChangeLines& changes) const;
    // The same before a new game takes them: it also refuses numbers that only a game which has them may keep (#1983).
    [[nodiscard]] std::string new_game_fault(const RuleChangeLines& changes) const;
    // The numbers of the program and what each table allows: for the reader of mods.
    [[nodiscard]] const RuleFile& base() const;
    [[nodiscard]] const sim::RuleLimits& limits() const;

private:
    friend std::shared_ptr<const PlayRules> play_rules(const Session& session);
    friend std::shared_ptr<const NewGameSet> new_game_rules(const Session& session);
    friend std::shared_ptr<const PlayRules> rules_of_file(const Session& session, std::span<const std::string> switches,
                                                          const RuleChangeLines& changes, bool remake);
    friend const sim::RaceRules& race_rules(const Session& session);
    friend const sim::RaceRules& new_game_race_rules(const Session& session);

    struct Tables;  // the program's numbers or a game's, their identity and every set with switches made of them
    struct Made;    // the tables of the program and those with the numbers of games
    [[nodiscard]] std::shared_ptr<const PlayRules> with(const RuleChangeLines& changes,
                                                        std::span<const std::string> options, bool remake) const;
    std::shared_ptr<Made> made_{};
};

// The rules of the running game: what the turn goes by, and so what every screen shows. Asked with the switches of this
// moment, so nothing old stays after a load; whoever keeps the pointer keeps the rules he asked for. A set stays as
// long as the tables, so a reference into one is safe. Null without tables.
[[nodiscard]] std::shared_ptr<const PlayRules> play_rules(const Session& session);
// Those of the game that is being set up (`session.new_game_rule_options`).
[[nodiscard]] std::shared_ptr<const NewGameSet> new_game_rules(const Session& session);
// Those of a file that is not the running game and names its switches itself: a save that is just being opened, a
// battle
// (--tactical). `changes`: the numbers that save has changed. `remake`: whether that game is one of the Remake; its
// mode counts, not that of the program (docs/design/modes.md).
[[nodiscard]] std::shared_ptr<const PlayRules> rules_of_file(const Session& session,
                                                             std::span<const std::string> switches,
                                                             const RuleChangeLines& changes, bool remake);
// Whether the game goes the original's way where no switch says otherwise (#1813): Classic, and a Remake game that was
// begun with sim::kOriginalWays.
[[nodiscard]] bool original_ways(const Session& session);
// Whose design of the largest class the person at the computer gets (sim::TurnState::largest_design).
[[nodiscard]] sim::LargestDesign largest_design_of(const Session& session);

// The costs of the race picks, which no switch reaches: those of the running game, and of the one being set up. Both
// stay as long as the tables.
[[nodiscard]] const sim::RaceRules& race_rules(const Session& session);
[[nodiscard]] const sim::RaceRules& new_game_race_rules(const Session& session);
// Which tables the running game goes by, with its changed numbers.
[[nodiscard]] const RulesIdentity& rules_identity(const Session& session);
// The numbers the running game has changed; none without a sidecar.
[[nodiscard]] const RuleChangeLines& active_rule_changes(const Session& session);

// The ids of the switches that are on in the running game; none without a sidecar.
[[nodiscard]] std::span<const std::string> active_rule_options(const Session& session);
// Whether the running game has the option of the rule registry (docs/design/rule-options.md).
[[nodiscard]] bool rule_option_on(const Session& session, std::string_view id);
// What the views of the running game follow: its rule options that change what a screen tells.
[[nodiscard]] sim::ViewOptions session_view_options(const Session& session);

// The folder of the rule tables; the program's own campaigns lie beside it. The error names every place that was
// searched.
[[nodiscard]] Expected<std::filesystem::path, std::string> rules_folder(const Options& options);
// Finds and loads the rule tables (data/rules next to the program, or --rules DIR): the 1.31 base set, read once at
// start. Errors name the folder, file, line and value, or every place that was searched. A number of the player's own
// tables beyond a limit narrowed since #1983 is limited, not refused, as in a game that is running (#2078); one outside
// the table's first range still stops the start. `limited` gets each limited one.
[[nodiscard]] Expected<RulesOfGame, std::string> load_rules(const Options& options,
                                                            std::vector<sim::KeptNumber>* limited = nullptr);
// What the player is told about them, "" when there is none.
[[nodiscard]] std::string limited_numbers_text(std::span<const sim::KeptNumber> limited, Language language);

}  // namespace openmoo2::app
