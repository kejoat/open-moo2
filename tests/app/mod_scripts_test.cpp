// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scripts of mods in the program (#2801) without the player's data: what a new game takes, the player's yes, whole
// turns with the real rules, saves with and without the mod, the recording, several people, and Classic.
#include "../../src/app/src/mod_scripts.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/app/src/campaign_script.hpp"
#include "../../src/app/src/game_inputs.hpp"
#include "../mods/mod_support.hpp"
#include "../new_game_input.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "mod_script_game.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/mission.hpp"

using namespace openmoo2;
using namespace mod_script_game;
namespace fs = std::filesystem;

namespace {

// "" or where two games differ: the number of bytes and the first places, with both values.
std::string difference(const save::Bytes& a, const save::Bytes& b) {
    if (a.size() != b.size()) {
        return std::format("{} bytes and {} bytes", a.size(), b.size());
    }
    std::string places;
    std::size_t count = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] != b[i] && ++count <= 24) {
            places += std::format(" {:#x}:{}/{}", i, a[i], b[i]);
        }
    }
    return count == 0 ? std::string{} : std::format("{} bytes differ:{}", count, places);
}

// Saves the running game, plays a turn, loads the save and plays the turn again: where both ends differ. The game was
// saved and loaded once before that, as every game a player goes on with.
std::string played_on_from_a_save(Game& g) {
    const auto load = [&g](int slot) {
        auto map = app::load_into_session(
            g.options, g.session, app::game_save_path(g.session, g.session.save_dir, std::format("SAVE{}", slot)));
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        CHECK((*map)->name() != "campaign-script");  // he knows the text of the script, if there is one
    };
    REQUIRE(app::save_to_slot(g.session, 2, "before").empty());
    load(2);
    REQUIRE(app::save_to_slot(g.session, 3, "script").empty());
    g.turn();
    const save::Bytes whole = g.bytes();
    load(3);
    g.turn();
    return difference(g.bytes(), whole);
}

constexpr const char* kCounts =
    "on('turn_start', function() act.add('count', 100) end)\n"
    "on('turn_end', function(e) act.add('count', 1) act.give_money(1, 10 + e.turn) act.tell(1, 'hello') end)";

}  // namespace

TEST_CASE("mod scripts in the program: a new game takes them, and the turns call them", "[app][mods][script]") {
    Game g("mod-script-turns");
    g.add(kCounts);
    const app::NewModScripts begun = g.begin();
    REQUIRE(begun.scripts);
    CHECK(g.count() == 100);
    CHECK(begun.told[0].empty());
    Game plain("mod-script-turns-plain");
    for (int n = 1; n <= 3; ++n) {
        g.turn();
        plain.turn();
        CHECK(g.count() == 100 + 101 * n);
        CHECK(std::ranges::count(g.session.pending_reports, "Mod \"Title of test.script\": Hello") == 1);
        g.session.pending_reports.clear();
    }
    CHECK(g.money() == plain.money() + 11 + 12 + 13);
    CHECK_FALSE(g.session.journal.empty());
}

TEST_CASE("mod scripts in the program: without one a game and its save are what they were", "[app][mods][script]") {
    Game with("mod-script-none"), without("mod-script-none-2");
    test::write_mod(with.root / "mods" / "off.ommod", scripted(kCounts));  // there, but not switched on
    with.begin();
    CHECK_FALSE(with.session.mod_scripts);
    for (int n = 0; n < 2; ++n) {
        with.turn();
        without.turn();
    }
    CHECK(difference(with.bytes(), without.bytes()) == "");
    CHECK(with.session.pending_reports == without.session.pending_reports);
    const save::Sidecar sidecar = app::make_sidecar(with.session, nullptr, false);
    CHECK(sidecar.mod_files.empty());
    CHECK(sidecar.mod_scripts.empty());
}

TEST_CASE("mod scripts in the program: nothing runs before the player has said yes", "[app][mods][script][security]") {
    Game g("mod-script-yes");
    g.add(kCounts);
    g.session.scripts_allowed.clear();
    // Switched on, but the text is another one than he has allowed (a folder of an author): said, and left out.
    const std::string told = app::take_mods(g.options, g.session);
    CHECK(told.find("You have not allowed the script of the mod \"Title of test.script\" yet") != std::string::npos);
    CHECK(g.session.new_game_mods.scripted.empty());
    // The window asks before it switches on, and only then.
    const auto shelf = std::make_shared<app::ModShelf>(app::look_at_mods(g.options, g.session));
    const auto actions = app::mod_actions(g.session, shelf);
    REQUIRE(shelf->files.size() == 1);
    bool switched = false;
    CHECK(actions.ask(0, [&switched] { switched = true; }).has_value());
    CHECK_FALSE(switched);
    app::allow_script_mark(g.session, mods::script_mark(*shelf->files[0].read.mod), false);
    CHECK_FALSE(actions.ask(0, [] {}).has_value());
    // --mod counts as a yes, for this run only.
    g.session.scripts_allowed.clear();
    app::Options run = g.options;
    run.mods = {(g.root / "mods" / "test.script.ommod").string()};
    CHECK(app::take_mods(run, g.session).empty());
    CHECK(g.session.new_game_mods.scripted.size() == 1);
    CHECK(g.session.options.allowed_scripts.empty());

    // A door that forgets to ask leads to a game without the script, never to a script.
    g.session.scripts_allowed.clear();
    save::SaveFile game = *g.session.save;
    const auto begun = app::begin_mod_scripts(g.session, game, true);
    REQUIRE(begun.has_value());
    REQUIRE(begun->scripts);
    CHECK(begun->scripts->front().end == mods::ScriptEnd::declined);
    CHECK(begun->scripts->front().values[0] == 0);
}

// What the player has allowed is all that decides what the script does and says: not only its text.
TEST_CASE("mod scripts in the program: the yes counts for all that a save carries of a mod",
          "[app][mods][script][security]") {
    Game g("mod-script-yes-all");
    g.add(kCounts);
    g.begin();
    CHECK_FALSE(app::mod_question_waits(g.session));
    const auto loaded = [&g](const test::ModFiles& files) {
        const auto mod = test::read_mod(files).mod;
        REQUIRE(mod);
        g.session.mod_scripts = std::make_shared<const mods::GameScripts>(mods::scripts_of(std::vector{mod}));
        return app::mod_question_waits(g.session);
    };
    CHECK_FALSE(loaded(scripted(kCounts)));  // the very same
    CHECK(loaded(scripted(kCounts, "test.script", 5)));
    CHECK(loaded(scripted(kCounts, "test.other")));
    for (const char* file : {"text/en.json", "text/de.json"}) {
        for (const char* text : {R"({"title": "Title of test.script", "hello": "Other words"})",
                                 R"({"title": "Another title", "hello": "Hello"})"}) {
            test::ModFiles files = scripted(kCounts);
            std::ranges::find(files, file, &std::pair<std::string, std::string>::first)->second = text;
            CHECK(loaded(files));
        }
    }
    // A yes to a campaign with the same text is none for the mod, nor the other way round.
    g.session.scripts_allowed.clear();
    app::allow_script_mark(g.session, sha256_hex(std::string_view{kCounts}), false);
    CHECK(loaded(scripted(kCounts)));
    // The question says that the answer lasts.
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        CHECK(app::mod_load_question(g.session, *g.session.mod_scripts)
                  .find(language == Language::german ? "Von jetzt an erlauben?" : "Allow them from now on?") !=
              std::string::npos);
        // The buttons of the box read YES and NO with every language of the data (#2907).
        CHECK(app::mod_load_question(g.session, *g.session.mod_scripts)
                  .find(language == Language::german ? "Bei NO geht" : "With NO this game") != std::string::npos);
    }
}

// The title and the words of a mod are its author's: the program's sentence around them must stay one.
TEST_CASE("mod scripts in the program: a message has the money of the player's data", "[app][mods][script]") {
    Game g("openmoo2-mod-script-money");
    test::ModFiles files = scripted("on('turn_end', function() act.tell(1, 'hello') end)");
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = R"({"title": "Loan", "hello": "Here are 200 {money}."})";
        }
    }
    g.add(files, "test.script");
    (void)g.begin();
    const mods::ScriptNews news{.script = 0, .text = "hello"};
    CHECK(app::mod_script_report(*g.session.mod_scripts, news, Language::german, {.money = "MC"})
              .ends_with("Here are 200 MC."));
    CHECK(app::units_of(g.session).money == "BC");  // this session has made-up English data
}

TEST_CASE("mod scripts in the program: who speaks can be read, whatever the mod says",
          "[app][mods][script][security]") {
    Game g("mod-script-words");
    test::ModFiles files = scripted("local a = 1");
    for (auto& [name, text] : files) {
        if (name.starts_with("text/")) {
            text = R"({"title": "Stars\" is good. \"Stars", "hello": "\n\n\n\n\n\n\n\nA\n\n\nB"})";
        }
    }
    const auto mod = test::read_mod(files).mod;
    REQUIRE(mod);
    const mods::GameScripts scripts = mods::scripts_of(std::vector{mod});
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const std::string told = app::mod_script_report(scripts, {.script = 0, .text = "hello"}, language);
        CHECK(told.starts_with("Mod \"Stars' is good. 'Stars\": "));
        CHECK(told.find('\n') == std::string::npos);
        for (const std::string& text : {told, app::mod_load_question(g.session, scripts),
                                        app::mod_script_question(g.session, mod->title("en"), false),
                                        app::mod_script_report(scripts, {.script = 0, .stopped = true}, language)}) {
            INFO(text);
            CHECK(std::ranges::count(text, '"') == 2);
        }
    }
}

TEST_CASE("mod scripts in the program: a save goes on when the mod is gone", "[app][mods][script][saves]") {
    Game g("mod-script-saves");
    g.add(kCounts);
    g.begin();
    g.turn();
    fs::remove_all(g.root / "mods");
    g.session.mods.clear();
    {
        Game control("mod-script-saves-control");  // without a mod: what loading does to any game
        control.turn();
        CHECK(played_on_from_a_save(control) == "");
    }
    CHECK(played_on_from_a_save(g) == "");
    REQUIRE(g.session.mod_scripts);
    CHECK(g.count() == 100 + 2 * 101);
    const auto path = app::game_save_path(g.session, g.session.save_dir, "SAVE3");
    CHECK(app::read_save_slot(path, 3).mods);  // the list of saves marks it, also without a changed number

    // On another PC the question comes first, and whatever way leads past it: no turn ends before the answer, or the
    // script would have missed one (the command line did that).
    g.session.scripts_allowed.clear();
    auto map = app::load_into_session(g.options, g.session, path);
    REQUIRE(map.has_value());
    CHECK((*map)->name() == "campaign-script");
    CHECK(app::mod_question_waits(g.session));
    const auto before = g.session.save;
    const std::int64_t count = g.count();
    CHECK(app::end_turn(g.session) == app::mod_question_waits_text(g.session));
    CHECK(g.session.save == before);
    CHECK(g.session.mod_scripts->front().runs());
    {  // nor does the part of the turn that runs them, whoever calls it
        auto state = save::to_turn_state(*g.session.save, "s");
        REQUIRE(state.has_value());
        const auto turn = app::mod_scripts_turn(g.session, *state, *app::play_rules(g.session));
        REQUIRE(turn.has_value());
        CHECK_FALSE(turn->refusal.empty());
        CHECK_FALSE(turn->after);
        CHECK(g.count() == count);
    }
    CHECK(app::behind_mod_question(g.session, std::move(*map))->name() == "campaign-script");  // it does not get lost
    map = app::map_behind_orders(g.options, g.session);  // nor behind --order, which builds the map anew
    REQUIRE(map.has_value());
    CHECK((*map)->name() == "campaign-script");
    app::allow_script_mark(g.session, mods::script_mark(*g.session.mod_scripts->front().mod), false);
    CHECK_FALSE(app::mod_question_waits(g.session));
    g.turn();
    CHECK(g.count() == count + 101);

    // Classic refuses it.
    g.session.program_mode = save::SidecarMode::classic;
    const auto classic = app::load_into_session(g.options, g.session, path);
    REQUIRE_FALSE(classic.has_value());
    CHECK(classic.error().find("scripts of mods") != std::string::npos);
    // Also one that has only half of it: Classic says nothing about mods.
    auto half = save::read_remake_save_file(path);
    REQUIRE(half.has_value());
    half->mod_scripts.clear();
    REQUIRE_FALSE(half->mod_files.empty());
    const auto bytes = save::serialize_remake_save(*half, "half");
    REQUIRE(bytes.has_value());
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    CHECK_FALSE(app::load_into_session(g.options, g.session, path).has_value());
}

// The start of a game tells each message in a box of its own, and a save made before they were read has them all.
TEST_CASE("mod scripts in the program: what they tell at the start is kept until it is read",
          "[app][mods][script][saves]") {
    Game g("mod-script-start");
    for (const char* id : {"test.a", "test.b", "test.c"}) {
        g.add("on('turn_start', function() act.tell(1, 'hello') end)", id);
    }
    const std::vector<std::string> all{"Mod \"Title of test.a\": Hello", "Mod \"Title of test.b\": Hello",
                                       "Mod \"Title of test.c\": Hello"};
    CHECK(g.begin().reports == all);
    REQUIRE(app::save_to_slot(g.session, 3, "start").empty());
    g.session.pending_reports.clear();
    REQUIRE(app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE3"))
                .has_value());
    CHECK(g.session.pending_reports == all);
}

// --no-mods leaves the folder alone; a loaded game keeps its own script.
TEST_CASE("mod scripts in the program: the window says what --no-mods does", "[app][mods][script]") {
    for (const Language language : {Language::english, Language::german}) {
        const std::string text = app::no_mods_text(language);
        INFO(text);
        CHECK(text.find(language == Language::german ? "Ein geladenes Spiel" : "A loaded game") != std::string::npos);
    }
}

TEST_CASE("mod scripts in the program: a damaged state never keeps a game from being loaded",
          "[app][mods][script][saves][security]") {
    Game g("mod-script-damaged");
    g.add(kCounts);
    g.begin();
    save::Sidecar good;
    app::write_mod_scripts(g.session, good);
    REQUIRE_FALSE(good.mod_files.empty());
    {
        save::Sidecar other = good;
        const std::string now = std::format(" {} runs", mods::kScriptRules);
        const std::size_t at = other.mod_scripts[0].find(now);
        REQUIRE(at != std::string::npos);
        other.mod_scripts[0].replace(at, now.size(), std::format(" {} runs", mods::kScriptRules + 1));
        const auto loaded = app::take_mod_scripts(g.session, other);
        REQUIRE(loaded.scripts);
        CHECK(loaded.scripts->front().end == mods::ScriptEnd::other_program);
        CHECK(loaded.told[0].find("\"Title of test.script\"") != std::string::npos);
        CHECK(loaded.told[1].find("\"Titel von test.script\"") != std::string::npos);
        CHECK(other.mod_files.empty());  // the session holds them from here on
    }
    save::Sidecar lost = good;
    lost.mod_files.resize(lost.mod_files.size() / 2);
    const auto loaded = app::take_mod_scripts(g.session, lost);
    CHECK_FALSE(loaded.scripts);
    CHECK(loaded.told[0].find("cannot be read") != std::string::npos);
}

TEST_CASE("mod scripts in the program: the recording takes their turns as they were", "[app][mods][script][saves]") {
    Game g("mod-script-replay");
    g.session.comforts.replays = true;
    g.add(kCounts);
    g.begin();
    for (int n = 0; n < 3; ++n) {
        g.turn();
    }
    const app::ReplayBytes image = app::replay_image(*g.session.save);
    auto player = app::ReplayPlayer::open(g.session);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    CHECK((*player)->problem().empty());
    CHECK((*player)->at_end());
    CHECK(app::replay_image(*(*player)->session().save) == image);
}

// What an order leaves the next real turn has to stand: technologies for everybody at every end of a turn, money at
// both ends of its range, relations up and down. Every technology is given once, also those an empire has.
TEST_CASE("mod scripts in the program: the turns behind every order run", "[app][mods][script]") {
    Game g("mod-script-orders");
    g.add(R"(on('turn_end', function(e)
  for who = 1, game.empires() do
    for n = 0, 17 do
      local number = (e.turn - 1) * 18 + n
      if number <= 211 then act.give_technology(who, number) end
    end
    act.give_money(who, e.turn % 2 == 0 and -1000000 or 1000000)
    if who > 1 then act.change_relation(1, who, e.turn % 2 == 0 and -100 or 100) end
  end
  act.add('count', 1)
end))");
    g.begin();
    for (int n = 1; n <= 14; ++n) {
        INFO("turn " << n);
        g.turn();
        CHECK(g.session.mod_scripts->front().runs());
        g.session.pending_reports.clear();
    }
    CHECK(g.count() == 14);
    const auto state = save::to_turn_state(*g.session.save, "s");  // a game that can be read
    CHECK(state.has_value());
}

// Random orders and the real turns behind them, with fixed seeds: whatever a mod orders, the next turn stands it, and
// the game can be written and read.
TEST_CASE("mod scripts in the program: real turns behind random orders", "[app][mods][script]") {
    for (const unsigned seed : {1U, 2U, 3U, 4U, 5U, 6U}) {
        INFO("seed " << seed);
        std::minstd_rand dice(seed);
        const auto pick = [&dice](int least, int most) {  // the same on every system, which a distribution is not
            return least + static_cast<int>(dice() % static_cast<unsigned>(most - least + 1));
        };
        Game g(std::format("mod-script-random-{}", seed));
        // Places of planets: those of the first colonies, and any others.
        const auto state = save::to_turn_state(*g.session.save, "places");
        REQUIRE(state.has_value());
        std::vector<std::string> places;
        for (int star = 0; star < state->num_stars; ++star) {
            for (int orbit = 0; orbit < 5; ++orbit) {
                const int planet = state->stars.i16(star, 0x4A + 2 * orbit);
                if (planet >= 0 && state->planets.i16(planet, 0) >= 0) {
                    places.push_back(std::format("{}, {}", star + 1, orbit + 1));
                }
            }
        }
        REQUIRE(places.size() == 3);
        const auto place = [&] {
            return pick(0, 2) > 0 ? places[static_cast<std::size_t>(pick(0, 2))]
                                  : std::format("{}, {}", pick(0, state->num_stars + 1), pick(1, 5));
        };
        std::string script;
        for (const char* moment : {"turn_start", "turn_end"}) {
            script += std::format("on('{}', function(e)\n", moment);
            for (int turn = 1; turn <= 8; ++turn) {
                script += std::format("if e.turn == {} then\n", turn);
                for (int n = pick(1, 30); n > 0; --n) {
                    const int who = pick(1, 3);
                    const int whom = who % 3 + 1;
                    switch (pick(0, 9)) {
                        case 6:
                            script += std::format("act.give_research({}, {})\n", who, pick(1, 1'000'000));
                            break;
                        case 7:
                        case 8:
                            for (int owner = 1; owner <= 3; ++owner) {  // one of them has the colony
                                script += std::format("act.add_people({}, {}, {})\n", owner, place(), pick(-42, 42));
                            }
                            break;
                        case 9: {
                            constexpr std::array<const char*, 4> kKinds{"none", "gold", "gems", "artifacts"};
                            script += std::format("act.set_special({}, '{}')\n", place(),
                                                  kKinds.at(static_cast<std::size_t>(pick(0, 3))));
                            break;
                        }
                        case 0:
                            script += std::format("act.give_money({}, {})\n", who, pick(-1'000'000, 1'000'000));
                            break;
                        case 1:
                        case 2:
                            script += std::format("act.give_technology({}, {})\n", who, pick(0, 211));
                            break;
                        case 3:
                            script += std::format("act.change_relation({}, {}, {})\n", who, whom, pick(-100, 100));
                            break;
                        case 4:
                            script += std::format("act.add('count', {})\n", pick(-5, 5));
                            break;
                        default:
                            script += std::format("act.tell({}, 'hello')\n", who);
                            break;
                    }
                }
                script += "end\n";
            }
            script += "end)\n";
        }
        g.add(script);
        g.begin();
        for (int turn = 1; turn <= 8; ++turn) {
            INFO("turn " << turn);
            g.turn();
            REQUIRE(g.session.mod_scripts->front().runs());
            g.session.pending_reports.clear();
            save::SaveFile game = *g.session.save;
            CHECK_FALSE(save::broken_link(game).has_value());
            const auto bytes = save::serialize_save(game, "random");
            REQUIRE(bytes.has_value());
            CHECK(save::parse_save(*bytes, "random", save::SaveLayout::of(game)).has_value());
        }
    }
}

// What is told in real turns, against a count of its own from the tables of the game: every colony, outpost and
// technology that came or went, also by an order between two turns, and the same when the game is saved and loaded
// before every turn.
TEST_CASE("mod scripts in the program: what happens in real turns is told (#2802)", "[app][mods][script][saves]") {
    constexpr int kTurns = 60, kEmpires = 3;
    test::ModFiles files = test::mod_files("test.news", "", R"("variables": [
{"id": "founded", "type": "counter", "max": 1000, "each_empire": true},
{"id": "lost", "type": "counter", "max": 1000, "each_empire": true},
{"id": "known", "type": "counter", "max": 1000, "each_empire": true},
{"id": "left", "type": "counter", "max": 1000}, {"id": "thrown", "type": "counter", "max": 1000000}])");
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    files.emplace_back("script/main.lua", R"(
on('colony_founded', function(e) act.add('founded_' .. e.who, 1) end)
on('colony_lost', function(e) act.add('lost_' .. e.who, 1) end)
on('technology_known', function(e) act.add('known_' .. e.who, 1) end)
on('turn_end', function(e) act.add('left', e.left_out) act.add('thrown', game.random(0, 1000)) end))");
    const auto reload = [](Game& g) {
        REQUIRE(app::save_to_slot(g.session, 3, "piece").empty());
        REQUIRE(
            app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE3"))
                .has_value());
    };
    Game whole("mod-moments-whole"), pieces("mod-moments-pieces");
    for (Game* g : {&whole, &pieces}) {
        g->add(files, "test.news");
        g->begin();
        reload(*g);  // as every game a player goes on with
    }
    const auto value = [](const Game& g, const std::string& id) {
        const mods::GameScript& script = g.session.mod_scripts->front();
        const auto at = std::ranges::find(script.mod->variables, id, &mods::ScriptVariable::id);
        REQUIRE(at != script.mod->variables.end());
        return script.values.at(static_cast<std::size_t>(at - script.mod->variables.begin()));
    };
    // Owner and kind of every planet, and the known technologies, read anew from the game as it stands.
    struct Look {
        std::map<int, std::pair<int, bool>> planets{};
        std::set<std::pair<int, int>> known{};
    };
    const auto look = [](const Game& g) {
        const auto state = save::to_turn_state(*g.session.save, "look");
        REQUIRE(state.has_value());
        Look out;
        for (int c = 0; c < state->num_colonies; ++c) {
            if (const int owner = state->colonies.i8(c, 0); owner >= 0 && owner < kEmpires) {
                out.planets[state->colonies.i16(c, 2)] = {owner, state->colonies.u8(c, 6) != 0};
            }
        }
        for (int who = 0; who < kEmpires; ++who) {
            for (int n = 1; n < 212; ++n) {
                if (state->players.u8(who, 0x117 + n) == 3) {
                    out.known.insert({who, n});
                }
            }
        }
        return out;
    };
    // A colony that comes between two turns, as by an order of the player.
    const auto settle = [](Game& g) {
        auto state = save::to_turn_state(*g.session.save, "settle");
        REQUIRE(state.has_value());
        for (int star = 0; star < state->num_stars; ++star) {
            bool quiet = true;  // no guard that would take it in the same turn
            for (int ship = 0; ship < state->num_ships; ++ship) {
                quiet = quiet && state->ships.i16(ship, 0x65) != star;
            }
            sim::MissionState none;
            if (quiet && sim::apply_campaign_order(
                             *state, {}, none,
                             {.kind = sim::CampaignOrderKind::create_colony, .who = 0, .star = star, .amount = 2},
                             nullptr, app::play_rules(g.session).get())
                             .empty()) {
                save::SaveFile game = *g.session.save;
                REQUIRE_FALSE(save::apply_turn_state(game, *state, "settle"));
                g.session.save = std::make_shared<const save::SaveFile>(std::move(game));
                return;
            }
        }
        FAIL("no place for a colony");
    };
    std::array<std::int64_t, kEmpires> founded{}, lost{}, known{};
    Look before = look(whole);
    for (int turn = 1; turn <= kTurns; ++turn) {
        INFO("turn " << turn);
        if (turn == 5) {
            settle(whole);
            settle(pieces);
        }
        reload(pieces);
        whole.turn();
        pieces.turn();
        REQUIRE(difference(whole.bytes(), pieces.bytes()) == "");
        REQUIRE(mods::script_lines(*whole.session.mod_scripts) == mods::script_lines(*pieces.session.mod_scripts));
        REQUIRE(whole.session.mod_scripts->front().runs());
        const Look now = look(whole);
        for (const auto& [planet, is] : now.planets) {
            const auto was = before.planets.find(planet);
            const bool other = was == before.planets.end() || was->second.first != is.first;
            founded.at(static_cast<std::size_t>(is.first)) +=
                other || (was->second.second && !is.second) ? std::int64_t{1} : std::int64_t{0};
        }
        for (const auto& [planet, was] : before.planets) {
            const auto is = now.planets.find(planet);
            const bool other = is == now.planets.end() || is->second.first != was.first;
            lost.at(static_cast<std::size_t>(was.first)) += other ? std::int64_t{1} : std::int64_t{0};
        }
        for (const auto& [who, n] : now.known) {
            known.at(static_cast<std::size_t>(who)) +=
                before.known.contains({who, n}) ? std::int64_t{0} : std::int64_t{1};
        }
        before = now;
        for (int who = 0; who < kEmpires; ++who) {
            const auto at = static_cast<std::size_t>(who);
            INFO("empire " << who + 1);
            REQUIRE(value(whole, std::format("founded_{}", who + 1)) == founded[at]);
            REQUIRE(value(whole, std::format("lost_{}", who + 1)) == lost[at]);
            REQUIRE(value(whole, std::format("known_{}", who + 1)) == known[at]);
        }
        whole.session.pending_reports.clear();
        pieces.session.pending_reports.clear();
    }
    CHECK(value(whole, "left") == 0);
    CHECK(founded[0] >= 1);               // by the order
    CHECK(founded[1] + founded[2] >= 1);  // by the turns themselves
    CHECK(known[1] >= 1);
    WARN("founded " << founded[0] << " " << founded[1] << " " << founded[2] << ", lost " << lost[0] + lost[1] + lost[2]
                    << ", known " << known[0] << " " << known[1] << " " << known[2]);
}

TEST_CASE("mod scripts in the program: with several people they do not count, and that is said",
          "[app][mods][script]") {
    Game g("mod-script-several");
    g.add(kCounts);
    const app::NewModScripts begun = g.begin(false);
    CHECK_FALSE(begun.scripts);
    CHECK(begun.told[0].find("only in a game with one person") != std::string::npos);
    CHECK(begun.told[1].find("\"Titel von test.script\"") != std::string::npos);
}

TEST_CASE("mod scripts in the program: the ninth is left out, and that is said", "[app][mods][script]") {
    Game g("mod-script-nine");
    for (int n = 1; n <= 9; ++n) {
        g.add(std::format("local n = {}", n), std::format("test.m{}", n));
    }
    const std::string told = app::take_mods(g.options, g.session);
    CHECK(g.session.new_game_mods.scripted.size() == 8);
    CHECK(told.find("the script of \"Title of test.m9\" is left out") != std::string::npos);
}

TEST_CASE("mod scripts in the program: why one stopped, in both languages", "[app][mods][script]") {
    Game g("mod-script-stop");
    g.add("on('turn_end', function() while true do end end)");
    g.begin();
    g.turn();
    const std::string told =
        "The script of the mod \"Title of test.script\" was stopped at the end of turn 1: it did too much work.";
    CHECK(std::ranges::count_if(g.session.pending_reports, [&](const std::string& r) { return r.starts_with(told); }) ==
          1);
    CHECK(app::mod_script_report(*g.session.mod_scripts, {.script = 0, .stopped = true}, Language::german)
              .starts_with("Das Skript des Mods \"Titel von test.script\" wurde am Ende von Spielzug 1 angehalten: Es "
                           "hat zu viel gerechnet."));
    g.session.pending_reports.clear();
    g.turn();  // told once
    CHECK(std::ranges::none_of(g.session.pending_reports,
                               [](const std::string& r) { return r.find("test.script") != std::string::npos; }));
}
