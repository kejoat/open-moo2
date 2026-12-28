// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The script of a campaign and the game (#159, docs/design/scripting.md section 7): what a script asks is answered from
// the state of the running map, what it orders becomes an order of the campaign (sim/mission.hpp), and the moments it
// hears of come from the rules of the turn, never from the screen.
//
// Nothing of a script lives between two turns but ScriptRun, plain values that belong to the state of the map: whoever
// saves, loads, drops a turn or runs it once more does that with these values and gets the same game again.
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/scripting/script_host.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/mission.hpp"

namespace openmoo2::campaign {

// The number of the prices, limits and moments a script runs with (docs/design/scripting.md sections 2 and 4). It goes
// up with every change after which the same script could end at another place: a saved game goes on without its script
// when the number is another one, and says so.
inline constexpr int kScriptRules = 1;
// Of one battle this many rounds are told.
inline constexpr int kMostRoundsTold = 30;

// The text of the script, nullptr when the campaign has none.
[[nodiscard]] const std::string* script_of(const Package& package) noexcept;
// Where it lies in a campaign, the one place there is.
inline constexpr std::string_view kScriptFile = "script/main.lua";
// SHA-256 of the text, for the save and for what the player has allowed; empty when there is none.
[[nodiscard]] std::string script_mark(const Package& package);

// How the script of a map stands.
enum class ScriptEnd : std::uint8_t {
    none,           // it runs, or the campaign has none
    fault,          // a fault stopped it: state.stop
    other_program,  // the game was saved with other prices and limits, or with another text
};
struct ScriptRun {
    std::string mark{};  // script_mark(); empty = no script on this map
    ScriptEnd end = ScriptEnd::none;
    scripting::ScriptState state{};
    // Texts it showed before the first turn: a save from there shows them again with the briefing.
    std::vector<std::string> first_texts{};
    bool ended_now = false;  // parse_script() has just ended it: the player is to be told. Not in a save
    [[nodiscard]] bool runs() const noexcept { return !mark.empty() && end == ScriptEnd::none; }
    // The map had a script and goes on without it: from then on the game's own victories win it, too.
    [[nodiscard]] bool gone() const noexcept { return !mark.empty() && end != ScriptEnd::none; }
    friend bool operator==(const ScriptRun&, const ScriptRun&) = default;
};
// Its lines in a save, further ones of the section of the map: parse_mission passes over them. None without a script.
[[nodiscard]] std::vector<std::string> script_lines(const ScriptRun& run);
// Back again. A script that this program would run in another way has ended (other_program), and so has one whose lines
// cannot be read: nothing about a script keeps a game from being loaded.
[[nodiscard]] ScriptRun parse_script(std::span<const std::string> lines, const Package& package);

// The map a script speaks of, with everything it needs; all of it outlives the MapScript.
struct ScriptedMap {
    const Package& package;
    const Station& station;
    const sim::Mission& mission;
    Level level = Level::normal;
    GameMode mode = GameMode::remake;  // Classic runs no script, whatever else has gone wrong before
    // For tests, in place of sim::carry_out_order: an order that fails in a way no order of today does.
    std::function<std::string(sim::TurnState&, sim::MissionState&, const sim::CampaignOrder&, sim::MissionStep&)>
        carry_out{};
};

// The script of one map for the length of one turn: made before the turn, thrown away after it. Without a script, or
// with one that has ended, every function does what the campaign does without it.
class MapScript {
public:
    // `state` and `run` are changed as the turn goes on; they belong to whoever drops or keeps the turn.
    MapScript(const ScriptedMap& map, sim::MissionState& state, ScriptRun& run);
    MapScript(const MapScript&) = delete;
    MapScript& operator=(const MapScript&) = delete;
    MapScript(MapScript&&) = delete;
    MapScript& operator=(MapScript&&) = delete;
    ~MapScript();

    // Why the script cannot be used, as a sentence for the author with file and line; empty = it can. A campaign does
    // not begin with such a script. In the middle of one the script has ended (ScriptEnd::fault), begin() or end_turn()
    // tells it, and the game goes on; only a fault of the PC is machine_fault().
    [[nodiscard]] const std::string& start_fault() const noexcept;

    // ---- the moments, in the order of a turn ----
    // Before the first turn, in place of sim::begin_mission: what the author gives at the start, then `goal_reached`
    // and `turn_start` of turn 1.
    [[nodiscard]] sim::MissionStep begin(sim::TurnState& game, const sim::TurnRules* rules);
    // A battle (sim::TurnHooks::battle_begins and battle_fought). The tables of the turn are lent just then, so only
    // flags and counters change at once; every other order waits for the end of the turn. The rounds are told one after
    // the other when the battle is over, however it was fought.
    void battle_begins(const sim::TurnState& game, const sim::BattleFight& fight);
    void battle_fought(const sim::TurnState& game, const sim::BattleFight& fight, int rounds);
    // After the turn, in place of sim::evaluate_mission: the orders of the battles, the campaign's own evaluation,
    // `goal_reached` for every goal, `turn_end`, and `turn_start` of the next turn when the map goes on.
    [[nodiscard]] sim::MissionStep end_turn(sim::TurnState& game, sim::UsualEnd usual, const sim::TurnRules* rules);

    // Why this PC could not run the script (no memory left, another C library): the turn must not count, for on another
    // PC it would come out differently. Empty = nothing of the kind.
    [[nodiscard]] const std::string& machine_fault() const noexcept;

private:
    class Access;
    struct Parts;
    std::unique_ptr<Parts> p_;
};

// What the tools say about a script (openmoo2-tool campaign check). It is run: first its text, then each of its
// functions on every map with made-up answers, several times. That finds words that are misspelt, names that the
// campaign does not have and faults in what is reached; it proves nothing about the rest.
struct ScriptReport {
    std::vector<Problem> problems{};
    std::vector<std::string> events{};  // the moments it listens to
    std::uint64_t instructions = 0;     // the most that one event took in the trial, at most what it may
    bool cut_short = false;             // the trial had calculated enough: not everything was tried
    bool turns_left_out = false;        // the script has more numbers than were tried as turns
    std::size_t trials = 0;
};
[[nodiscard]] ScriptReport try_script(const Package& package);

// "main.lua:3: words" as a problem of the file with its line.
[[nodiscard]] Problem script_problem(std::string_view message, bool warning = false);

}  // namespace openmoo2::campaign
