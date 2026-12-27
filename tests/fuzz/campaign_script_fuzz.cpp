// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for a script inside of a campaign (#159): arbitrary bytes as the script of a map with everything a
// script can name, played for four turns with battles on a new game from made-up names and the real rules. No script
// may crash the game or leave it in a state that cannot be saved, and the same game must come out when it is saved and
// loaded before every turn and every turn is run once and dropped before it counts. What a script may not do without an
// order: a turn after its fault leaves the game as the turn without a script does.
// Seeds: small scripts of our own that use the names below (tests/fuzz/campaign-script-seeds).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
// The made-up game checks itself with the words of the unit tests, which there are none of here.
#undef REQUIRE
#define REQUIRE(what) \
    if (!(what))      \
    __builtin_trap()

#include "../new_game_input.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"

namespace {

using namespace openmoo2;
using namespace openmoo2::campaign;

[[noreturn]] void wrong() {
    __builtin_trap();
}

constexpr std::string_view kCampaign = R"({
"format": "openmoo2-campaign", "format_version": "1.0",
"package": { "id": "test.fuzz", "version": "1.0.0", "title": "title", "authors": [{ "name": "A" }], "licence": "CC0", "languages": ["en"], "default_language": "en" },
"start": "first", "player": { "race": 3, "banner": 2 }, "script": "script/main.lua",
"variables": [{ "id": "met", "type": "flag" }, { "id": "trust", "type": "counter", "min": -5, "max": 50, "start": 5 }],
"nodes": [
{ "id": "first", "kind": "map", "title": "title", "galaxy": { "source": "generated", "seed": 7, "size": 0 },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }, { "id": "third", "control": "computer" }],
"places": [{ "id": "gate", "star": 1 }, { "id": "home", "star": 2 }, { "id": "far", "star": 9 }],
"goals": [
{ "id": "hold", "when": { "is": "owns_systems", "who": "player", "count": 3 }, "then": [{ "do": "give_money", "who": "player", "amount": 7 }, { "do": "end_goal", "goal": "secret", "state": "reached" }] },
{ "id": "rich", "need": "optional", "when": { "is": "treasury", "who": "player", "at_least": 500 } },
{ "id": "secret", "need": "optional", "hidden": true, "when": { "is": "flag", "variable": "met" } }],
"links": [{ "on": "won", "to": "good" }, { "on": "peace", "to": "good" }] },
{ "id": "good", "kind": "ending", "title": "title", "result": "victory" }] })";

// The game every input begins with, and the rules it is played by; made once.
struct World {
    sim::TurnState game{};
    sim::TurnRules rules{};
};
const World& world() {
    static const World made = [] {
        World out;
        auto rules = sim::TurnRules::from_rule_file(*test::rules().numbers);
        auto save = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
        if (!rules || !save) {
            wrong();
        }
        out.rules = std::move(*rules);
        auto state = save::to_turn_state(*save, "new");
        if (!state) {
            wrong();
        }
        out.game = std::move(*state);
        return out;
    }();
    return made;
}

struct Played {
    sim::TurnState game{};
    sim::MissionState state{};
    ScriptRun run{};
    std::vector<sim::MissionNews> news{};
};

bool same_game(const sim::TurnState& a, const sim::TurnState& b) {
    const auto same = [](const sim::RecordTable& x, const sim::RecordTable& y) {
        return std::ranges::equal(x.bytes(), y.bytes()) && x.marks() == y.marks();
    };
    return same(a.players, b.players) && same(a.colonies, b.colonies) && same(a.planets, b.planets) &&
           same(a.stars, b.stars) && same(a.leaders, b.leaders) && same(a.ships, b.ships) &&
           a.rng.seed() == b.rng.seed() && a.num_ships == b.num_ships && a.num_colonies == b.num_colonies;
}

// One turn as the program does it, without the turn of the rules itself: battles, then its end.
void turn(const ScriptedMap& map, Played& p, int number) {
    MapScript script(map, p.state, p.run);
    for (int battle = 0; battle < number; ++battle) {
        const sim::BattleFight fight{.attacker = battle == 0 ? 1 : 9, .defender = 0, .star = 1 + battle};
        script.battle_begins(p.game, fight);
        script.battle_fought(p.game, fight, 2 * number);
    }
    ++p.game.stardate;
    const sim::MissionStep step = script.end_turn(p.game, sim::UsualEnd::none, &world().rules);
    p.news.insert(p.news.end(), step.news.begin(), step.news.end());
}

// The whole map; `pieces`: saved and loaded before every turn, and every turn run once for nothing.
Played play(const ScriptedMap& map, const std::string& mark, bool pieces) {
    Played p{.game = world().game,
             .state = start_map(start_run(map.package, Level::normal, 1), map.mission),
             .run = {.mark = mark}};
    p.news = MapScript(map, p.state, p.run).begin(p.game, &world().rules).news;
    for (int number = 1; number <= 4; ++number) {
        if (pieces) {
            Played for_nothing = p;
            turn(map, for_nothing, number);
            const auto state = parse_mission(mission_lines(p.state));
            const auto run = parse_script(script_lines(p.run), map.package);
            if (!state || !run || !(*state == p.state) || !(*run == p.run)) {
                wrong();
            }
            p.state = *state;
            p.run = *run;
        }
        turn(map, p, number);
        if (!sim::fits_mission(map.mission, p.state)) {
            wrong();
        }
    }
    return p;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    std::string text(reinterpret_cast<const char*>(data), size);
    PackageFiles files{{{"campaign.json", std::string{kCampaign}},
                        {"script/main.lua", std::move(text)},
                        {"text/en.json", R"({ "title": "T", "hello": "H" })"}}};
    const auto package = open_package(std::move(files));
    if (!package) {
        return 0;  // no text a script may have
    }
    const Station& station = *(*package)->campaign.station("first");
    const sim::Mission mission = make_mission((*package)->campaign, station.map, Level::normal);
    const ScriptedMap map{.package = **package, .station = station, .mission = mission, .level = Level::normal};
    {
        sim::MissionState state = start_map(start_run(**package, Level::normal, 1), mission);
        ScriptRun run{.mark = script_mark(**package)};
        if (!MapScript(map, state, run).start_fault().empty()) {
            (void)try_script(**package);
            return 0;
        }
    }
    const Played whole = play(map, script_mark(**package), false);
    const Played pieces = play(map, script_mark(**package), true);
    if (!(whole.state == pieces.state) || !(whole.run == pieces.run) || whole.news != pieces.news ||
        !same_game(whole.game, pieces.game)) {
        wrong();
    }
    if (whole.game.rng.seed() != world().game.rng.seed()) {
        wrong();  // no order draws from the random stream of the game
    }
    return 0;
}
