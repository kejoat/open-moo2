// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the scripts of mods (#2801). The first byte says what the others are:
//   's' or anything else: the script of a mod, played beside a second mod for four turns on a new game from made-up
//       names and the real rules; its questions get each answer in turn, or none (#2845). No script may crash the game
//       or draw from its random numbers, and the same game must come out when it is saved and loaded before every turn
//       and every turn is run once and dropped before it counts. What Classic makes of it is nothing at all.
//   'l': the lines of a save about two scripts. Whatever they say, they are read; what runs on has values inside its
//       limits, and what is written again is read as the same.
//   'f': the archive of a save with the scripts in it.
//   'w': window.lua of a mod (#2804, #2846), its page and two panels, filled with the facts of a small and of a large
//   empire. Twice the same page
//       comes out, inside of every limit, and the same when only something changes that the player may not know.
// Seeds: small texts of our own (tests/fuzz/mod-script-seeds).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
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
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/package/archive.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/map_counts.hpp"

namespace {

using namespace openmoo2;

[[noreturn]] void wrong() {
    __builtin_trap();
}

constexpr std::string_view kMod = R"({
"format": "openmoo2-mod", "format_version": "1.0",
"package": { "id": "test.fuzz", "version": "1.0.0", "title": "title", "authors": [{ "name": "A" }], "licence": "CC0", "languages": ["en"], "default_language": "en" },
"variables": [{ "id": "met", "type": "flag" }, { "id": "trust", "type": "counter", "min": -5, "max": 50, "start": 5 },
{ "id": "debt", "type": "counter", "max": 9, "each_empire": true }], "shown": ["sum", "left"] })";
constexpr std::string_view kOther =
    "on('turn_end', function() act.add('trust', 1) act.give_money(1, game.counter('trust')) end)";

const sim::RuleLimits& limits() {
    static const sim::RuleLimits all = content::rule_limits(*test::rules().numbers);
    return all;
}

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

std::span<const std::uint8_t> bytes_of(std::string_view text) {
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

// A mod with this script; null = no text a script may have.
std::shared_ptr<const mods::Mod> mod_of(std::string_view script, std::string_view window = "local a = 1") {
    const std::vector<formats::ZipFile> files{
        {.name = "mod.json", .bytes = bytes_of(kMod)},
        {.name = "script/main.lua", .bytes = bytes_of(script)},
        {.name = "script/window.lua", .bytes = bytes_of(window)},
        {.name = "text/en.json", .bytes = bytes_of(R"({ "title": "T", "hello": "H", "sum": "{1} and {2}" })")}};
    const auto archive = package::Archive::read_bytes(mods::mod_format(), formats::write_stored_zip(files), "fuzz");
    if (!archive) {
        return nullptr;
    }
    return mods::read_mod(**archive, *test::rules().numbers, limits()).mod;
}

mods::ReadScripts read_again(std::span<const std::uint8_t> files, std::span<const std::string> lines) {
    return mods::read_scripts(files, lines, *test::rules().numbers, limits());
}

bool same_game(const sim::TurnState& a, const sim::TurnState& b) {
    const auto same = [](const sim::RecordTable& x, const sim::RecordTable& y) {
        return std::ranges::equal(x.bytes(), y.bytes()) && x.marks() == y.marks();
    };
    return same(a.players, b.players) && same(a.colonies, b.colonies) && same(a.planets, b.planets) &&
           same(a.stars, b.stars) && same(a.leaders, b.leaders) && same(a.ships, b.ships) &&
           a.rng.seed() == b.rng.seed();
}

struct Played {
    mods::GameScripts scripts{};
    sim::TurnState game{};
    std::vector<mods::ScriptNews> news{};
};

// A question that waits is whole, and for a person. It gets its first answer, its second one, or none at all.
void answer(mods::GameScript& s, int person, std::int64_t n) {
    if (!s.asked) {
        return;
    }
    const mods::AskedQuestion& q = *s.asked;
    if (!s.runs() || q.given || q.empire != person || q.answers.empty() || q.answers.size() > scripting::kMostAnswers ||
        q.closed >= q.answers.size()) {
        wrong();
    }
    if (n % 3 != 0) {
        s.asked->given = static_cast<std::uint8_t>(static_cast<std::size_t>(n % 3 - 1) % q.answers.size());
    }
}

// What a turn does that scripts are told of: a battle, a technology, and a colony that changes hands.
void happen(sim::TurnState& game) {
    const int n = static_cast<int>(game.stardate % 200);
    game.effects.clear();
    game.effects.push_back({25, "battles", {1, n % 3, (n + 1) % 3, n % 20, -1, 1}});
    game.effects.push_back({25, sim::kMapCountEffect, {0, n % 3, (n + 1) % 3, n % 20, -1, 1}});
    constexpr int kTechnology = 0x117, kKnown = 3;
    game.players.w8(n % 3, kTechnology + 1 + n, kKnown);
    game.colonies.w8(n % 3, 0, (n + 1) % 3);
}

void turn(Played& p, bool begins) {
    for (mods::GameScript& s : p.scripts) {
        answer(s, 0, p.game.stardate);
    }
    p.game.stardate += begins ? 0 : 1;
    if (!begins) {
        happen(p.game);
    }
    const mods::ScriptsStep step = mods::run_scripts(p.scripts, p.game, world().rules, GameMode::remake, begins);
    if (!step.machine_fault.empty()) {
        wrong();
    }
    p.news.insert(p.news.end(), step.news.begin(), step.news.end());
}

// Four turns; `pieces`: saved and loaded before every turn, and every turn run once for nothing.
Played play(const mods::GameScripts& scripts, bool pieces) {
    Played p{.scripts = scripts, .game = world().game};
    turn(p, true);
    for (int n = 0; n < 4; ++n) {
        if (pieces) {
            Played for_nothing = p;
            turn(for_nothing, false);
            mods::ReadScripts read = read_again(mods::script_files(p.scripts), mods::script_lines(p.scripts));
            if (read.lost != 0 || read.scripts.size() != p.scripts.size() ||
                mods::script_lines(read.scripts) != mods::script_lines(p.scripts)) {
                wrong();
            }
            p.scripts = std::move(read.scripts);
        }
        turn(p, false);
    }
    return p;
}

void play_script(std::string_view text) {
    const auto mod = mod_of(text);
    static const std::shared_ptr<const mods::Mod> other = mod_of(kOther);
    if (!mod) {
        return;
    }
    const mods::GameScripts scripts = mods::scripts_of(std::vector{mod, other});
    const Played whole = play(scripts, false);
    const Played pieces = play(scripts, true);
    if (whole.scripts[0].dice != pieces.scripts[0].dice || !same_game(whole.game, pieces.game) ||
        whole.news != pieces.news || mods::script_lines(whole.scripts) != mods::script_lines(pieces.scripts)) {
        wrong();
    }
    if (whole.game.rng.seed() != world().game.rng.seed()) {
        wrong();  // no order draws from the random stream of the game
    }
    if (!whole.scripts[1].runs()) {
        wrong();  // a mod never ends the script of another one
    }
    mods::GameScripts classic = scripts;
    sim::TurnState game = world().game;
    (void)mods::run_scripts(classic, game, world().rules, GameMode::classic);
    if (!same_game(game, world().game) || !classic[0].runs()) {
        wrong();
    }
    (void)mods::try_script(*mod);
}

// What was read out of a save can be played and written, and is then read as the same.
void use(mods::ReadScripts read) {
    for (const mods::GameScript& s : read.scripts) {
        if (!s.mod || s.values.size() != s.mod->variables.size()) {
            wrong();
        }
        for (const mods::ShownNumber& n : s.shown) {
            if (n.name >= s.mod->shown.size() || n.empire >= 13 || n.number > mods::kMostCounter ||
                n.number < -mods::kMostCounter) {
                wrong();
            }
        }
        if (s.asked &&
            (!s.runs() || s.asked->empire >= 13 || s.asked->turn < 1 || s.asked->answers.empty() ||
             s.asked->answers.size() > scripting::kMostAnswers || s.asked->closed >= s.asked->answers.size() ||
             s.asked->given.value_or(0) >= s.asked->answers.size())) {
            wrong();
        }
        for (std::size_t i = 0; i < s.values.size(); ++i) {
            const sim::MissionVariable& limit = s.mod->variables[i].limits;
            if (s.values[i] < limit.min || s.values[i] > limit.max) {
                wrong();
            }
        }
    }
    const auto lines = mods::script_lines(read.scripts);
    if (mods::script_lines(read_again(mods::script_files(read.scripts), lines).scripts) != lines) {
        wrong();
    }
    sim::TurnState game = world().game;
    (void)mods::run_scripts(read.scripts, game, world().rules, GameMode::remake);
}

// An empire without anything, and one with more of everything than a page can hold.
mods::WindowFacts facts_of(bool large) {
    mods::WindowFacts out{.turn = large ? 400 : 1, .person = 1, .own_name = "People {1}"};
    for (std::int32_t i = 0; large && i < 400; ++i) {
        out.turns.push_back({.turn = i, .income = i - 200});
        out.colonies.push_back({.name = "Colony", .population = i});
        if (i < 12) {
            out.empires.push_back({.name = "Empire", .relation = static_cast<std::uint8_t>(i), .trade = i});
        }
    }
    return out;
}

void fill(std::string_view window) {
    const auto mod = mod_of("local a = 1", window);
    if (!mod) {
        return;
    }
    const std::vector<mods::ShownNumber> his{{.empire = 1, .name = 0, .number = 7}};
    const std::vector<mods::ShownNumber> with_others{{.empire = 0, .name = 0, .number = 666},
                                                     {.empire = 0, .name = 1, .number = 666},
                                                     {.empire = 1, .name = 0, .number = 7}};
    for (const auto& [large, panel] : std::initializer_list<std::pair<bool, std::string_view>>{
             {false, {}}, {true, {}}, {false, "map"}, {true, "colony"}}) {
        mods::WindowFacts facts = facts_of(large);
        facts.colony_on_screen = panel == "colony" ? 400 : 0;
        const mods::FilledWindow page = mods::fill_window(*mod, his, facts, "en", panel);
        const mods::FilledWindow again = mods::fill_window(*mod, with_others, facts, "en", panel);
        if (page.parts != again.parts || page.fault != again.fault || page.detail != again.detail ||
            page.instructions != again.instructions) {
            wrong();  // the numbers of another person are not his
        }
        if (page.fault == scripting::Fault::machine || (page.fault != scripting::Fault::none && !page.parts.empty()) ||
            page.parts.size() > scripting::kMostPageParts) {
            wrong();
        }
        std::size_t rows = 0;
        for (const mods::WindowPart& part : page.parts) {
            rows += part.rows.size();
            if (part.columns.size() > scripting::kMostPageColumns || part.text.find('\n') != std::string::npos ||
                std::ranges::any_of(part.rows, [&](const auto& r) { return r.size() != part.columns.size(); })) {
                wrong();
            }
        }
        if (rows > scripting::kMostPageRows) {
            wrong();
        }
    }
    (void)mods::try_script(*mod);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size == 0) {
        return 0;
    }
    const std::string_view rest(reinterpret_cast<const char*>(data) + 1, size - 1);
    static const mods::GameScripts two = mods::scripts_of(std::vector{mod_of(kOther), mod_of(kOther)});
    if (data[0] == 'l') {
        // "MARK" stands for the number of the text, which nobody would guess.
        std::vector<std::string> lines;
        for (std::size_t at = 0; at < rest.size() && lines.size() < 1000;) {
            const std::size_t end = std::min(rest.find('\n', at), rest.size());
            std::string line{rest.substr(at, end - at)};
            if (const std::size_t mark = line.find("MARK"); mark != std::string::npos) {
                line.replace(mark, 4, mods::script_mark(*two[0].mod));
            }
            lines.push_back(std::move(line));
            at = end + 1;
        }
        use(read_again(mods::script_files(two), lines));
    } else if (data[0] == 'f') {
        use(read_again({data + 1, size - 1}, mods::script_lines(two)));
    } else if (data[0] == 'w') {
        fill(rest);
    } else {
        play_script(rest);
    }
    return 0;
}
