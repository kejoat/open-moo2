// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The scripts of mods in a game (#2801, docs/design/scripting.md section 12; Remake only). Each mod may bring one. It
// runs behind a finished turn in the closed room of the campaigns' scripts: what it asks is answered from the state of
// the game, what it orders goes through the checked orders of the campaigns (sim/mission.hpp).
//
// A game holds its scripts itself: the text, its words and what it remembers stand in the save, so nothing changes when
// the mod is gone. Nothing lives between two turns but these plain values, so a turn that is dropped, run again or
// loaded gives the same game.
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/mods/mod.hpp"
#include "openmoo2/scripting/script_host.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::mods {

// The number of the prices, limits and moments a mod's script runs with. It goes up with every change after which the
// same script could do something else: a saved game goes on without it when the number is another one, and says so.
// The older numbers go on as they began, with the list of functions of their time (FunctionInfo::since): a game keeps
// its number. 2: act.show (#2804). 3: act.ask and its answer (#2845); what happens in a turn, the dice, three orders
// (#2802). 4: questions about single stars, colonies, ships and leaders (#2951). 5: use() (#2953). When a price, a
// limit or a moment changes, kOldestRules becomes the new number.
inline constexpr int kScriptRules = 5;
inline constexpr int kOldestRules = 1;
static_assert(kScriptRules == scripting::newest_version(scripting::Owner::mod),
              "the rules are the version of the list");
inline constexpr std::size_t kMostScripts = 8;  // in a game; more do not count, and the player is told
// Messages and questions to one person at the end of a turn, of all scripts together: each is a box to click away.
inline constexpr std::ptrdiff_t kMostMessages = 8;
// Lines in the journal of the game at the end of a turn, of all scripts together: it holds the player's own orders, and
// has an end (save/remake_save.hpp). An order that changes nothing gets none.
inline constexpr std::size_t kMostJournalLines = 32;
// The files of all scripts in a save: each with the names and heads of its small archive.
inline constexpr std::size_t kMostScriptFiles = kMostScripts * (kMostCarried + (std::size_t{64} << 10));

// How a script stands.
enum class ScriptEnd : std::uint8_t {
    none,           // it runs
    fault,          // a fault stopped it: state.stop
    other_program,  // the game was saved with other prices and limits, or its lines cannot be read
    declined,       // the player has said no to it in this game
};

// A number that the script has shown one person (act.show): it stays until the script overwrites it. Only the windows
// of that person read it.
struct ShownNumber {
    std::uint8_t empire = 0;  // from 0
    std::uint8_t name = 0;    // place in Mod::shown
    std::int64_t number = 0;
    friend bool operator==(const ShownNumber&, const ShownNumber&) = default;
};

// A question of the script to one person (act.ask). It waits from the end of a turn to the end of the next one and is
// answered then whatever has happened: without an answer of his the one for "closed" counts.
struct AskedQuestion {
    std::uint8_t empire = 0;             // from 0
    std::int64_t turn = 0;               // the turn in which he can answer
    std::string text{};                  // keys of texts
    std::vector<std::string> answers{};  // 1 to scripting::kMostAnswers
    std::uint8_t closed = 0;             // place in `answers`
    std::optional<std::uint8_t> given{};
    friend bool operator==(const AskedQuestion&, const AskedQuestion&) = default;
};

// What the scripts of a game saw of it last: whose colonies and outposts there are, and who knows what. Founded, lost
// and known are the differences to now, so what an order does between two turns is told, too. Taken when all scripts
// have run: what they do themselves is nothing that happens.
struct SeenGame {
    struct Planet {
        std::int8_t owner = -1;  // from 0
        bool outpost = false;
        friend bool operator==(const Planet&, const Planet&) = default;
    };
    static constexpr std::size_t kTechnologies = 212;
    std::vector<Planet> planets{};                           // by the number of the game
    std::vector<std::bitset<kTechnologies>> technologies{};  // by empire
    friend bool operator==(const SeenGame&, const SeenGame&) = default;
};

// One script of a game with what it remembers.
struct GameScript {
    std::shared_ptr<const Mod> mod{};  // of a loaded game: made of what the save holds, never of a file in the folder
    ScriptEnd end = ScriptEnd::none;
    int rules = kScriptRules;  // what it runs with: of the program in which the game was begun
    scripting::ScriptState state{};
    std::vector<std::int64_t> values{};  // by Mod::variables
    std::vector<ShownNumber> shown{};    // by empire and name, each once
    std::optional<AskedQuestion> asked{};
    std::uint64_t dice = 0;  // where its own row of numbers stands (throw_dice)
    // The same one for all scripts of a game; null when this one does not listen to such things, or has not looked yet.
    std::shared_ptr<const SeenGame> seen{};
    // The last turn of the player that is settled (#2847): at its start the script has given its orders, or might not
    // give any. So it acts at most once in a turn, however often the game is loaded. Only of a mod that asks for it.
    std::int64_t settled = 0;
    bool ended_now = false;  // read_scripts() has just ended it: the player is to be told. Not in a save
    [[nodiscard]] bool runs() const noexcept { return mod != nullptr && end == ScriptEnd::none; }
    // The question that still wants an answer; null = none. It goes with its script.
    [[nodiscard]] const AskedQuestion* open_question() const noexcept {
        return runs() && asked && !asked->given ? &*asked : nullptr;
    }
};
using GameScripts = std::vector<GameScript>;

// SHA-256 of all that a save carries of the mod: mod.json with the start values, the words and the script. That is what
// the player allows, for each of them decides what the script does or says. Empty without a script.
[[nodiscard]] std::string script_mark(const Mod& mod);
// The scripts a new game begins with: of the mods in their order, those without one passed over, at most kMostScripts.
// Each gets dice of its own, which begin with the seed of the galaxy and its script_mark().
[[nodiscard]] GameScripts scripts_of(std::span<const std::shared_ptr<const Mod>> mods, std::uint32_t galaxy_seed = 0);

// The dice of one script: a whole number from `from` to `to`, both included and each as likely as the others. `from` is
// not above `to`. Never the random numbers of the game.
[[nodiscard]] std::int64_t throw_dice(std::uint64_t& dice, std::int64_t from, std::int64_t to) noexcept;

// ---- in a save ----

// What a save holds: the scripts as small mod files in one archive, and a line for each value. Both empty without one.
[[nodiscard]] std::vector<std::uint8_t> script_files(const GameScripts& scripts);
[[nodiscard]] std::vector<std::string> script_lines(const GameScripts& scripts);
// Back again. Nothing about a script keeps a game from being loaded: one that this program would run in another way has
// ended, one that cannot be read at all is `lost`.
struct ReadScripts {
    GameScripts scripts{};
    std::size_t lost = 0;
};
[[nodiscard]] ReadScripts read_scripts(std::span<const std::uint8_t> files, std::span<const std::string> lines,
                                       const RuleFile& base, const sim::RuleLimits& limits);

// ---- a turn ----

// What the player is told, in its order.
struct ScriptNews {
    std::size_t script = 0;  // place in GameScripts
    int empire = -1;         // the person a message is for
    std::string text{};      // key of the text
    bool stopped = false;    // no message: the script has ended, state.stop says why
    friend bool operator==(const ScriptNews&, const ScriptNews&) = default;
};
struct ScriptsStep {
    std::vector<ScriptNews> news{};
    std::vector<int> asked{};            // the empires whose persons got a question, which stands in GameScript::asked
    std::vector<std::string> journal{};  // the orders that changed the game, the first kMostJournalLines of them
    bool game_changed = false;
    // Why this PC could not run a script (no memory left, another C library): the turn must not count. Empty = it
    // could.
    std::string machine_fault{};
};
// Behind a finished turn: `answered` of every script whose question has waited, in their order; what has happened since
// the last turn (TurnState::effects are still those of the turn); `turn_end` of every script; `turn_start` of the next
// turn. With `begins`, before the first turn, only the last one. `scripts` and `game` change; whoever drops the turn
// drops both. Classic runs none, whatever else has gone wrong before.
[[nodiscard]] ScriptsStep run_scripts(GameScripts& scripts, sim::TurnState& game, const sim::TurnRules& rules,
                                      GameMode mode, bool begins = false);

// ---- for authors ----

// What openmoo2-tool mod check says about a script. It is run: first its text, then its functions with made-up answers,
// in a hundred turns; window.lua is filled with small and large facts and with none. That finds misspelt words and
// faults in what is reached; it proves nothing about the rest.
struct ScriptReport {
    std::vector<package::Problem> problems{};
    std::vector<std::string> events{};      // the moments it listens to
    std::uint64_t instructions = 0;         // the most that one event took
    std::uint64_t window_instructions = 0;  // the most that filling its page took; 0 = it has no window.lua
    std::uint64_t panel_instructions = 0;   // the same of its panels, which have a smaller limit; 0 = it has none
    std::size_t runs = 0;                   // how often main.lua was run
    bool cut_short = false;                 // the trial had calculated enough: not everything was tried
    std::uint32_t used = 0;                 // one bit for each of Mod::lib that the trial has reached
};
[[nodiscard]] ScriptReport try_script(const Mod& mod);

}  // namespace openmoo2::mods
