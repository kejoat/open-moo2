// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scripts of mods in the program (#2801) without the player's data: what a new game takes, the player's yes, whole
// turns with the real rules, saves with and without the mod, the recording, several people, and Classic.
#include "../../src/app/src/mod_scripts.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <random>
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

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kTreasury = 0x32;

test::ModFiles scripted(const std::string& script, const std::string& id = "test.script", int start = 0) {
    test::ModFiles files = test::mod_files(
        id, "", std::format(R"("variables": [{{"id": "count", "type": "counter", "max": 1000, "start": {}}}])", start));
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = std::format(R"({{"title": "Title of {}", "hello": "Hello"}})", id);
        } else if (name == "text/de.json") {
            text = std::format(R"({{"title": "Titel von {}", "hello": "Hallo"}})", id);
        }
    }
    files.emplace_back("script/main.lua", script);
    return files;
}

// A new game of three empires from made-up names, whose turns can be played with the real rules, and a folder of mods.
struct Game {
    fs::path root;
    app::Options options;
    app::Session session;

    explicit Game(const std::string& name) {
        const fs::path data = test::make_galaxy_data(name + "-data");
        root = test::unique_root(name);
        fs::create_directories(root / "start");
        auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(7), "s.gam");
        REQUIRE(parsed.has_value());
        parsed->header.header_u32_0 = save::kFormatVersion;
        for (save::Colony& c : parsed->colonies) {
            c.owner = save::kColonyFreeOwner;
            c.raw[0] = save::kColonyFreeOwner;
        }
        parsed->header.colony_slot_high_water = 10;
        parsed->header.raw[save::kGameModeOffset] = 0;
        parsed->header.stardate_x10 = 35000;
        parsed->header.raw[save::kStardateHighOffset] = 0;
        parsed->header.raw[save::kStardateHighOffset + 1] = 0;
        const fs::path start = root / "start" / "START.GAM";
        REQUIRE(save::write_original_save_file(start, *parsed).has_value());
        session.rules = std::make_shared<const content::GameRules>(test::shipped_rules());
        session.game_mode = session.program_mode.emplace(save::SidecarMode::modern);
        session.save_dir = root / "saves";
        options.data_dir = data.string();
        options.load = start.string();
        options.mods_dir = (root / "mods").string();
        const auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        sim::NewGameSettings settings;
        settings.players = 3;
        settings.galaxy_size = 0;
        settings.tech_level = 1;
        auto built = save::build_new_game_save(test::make_input(settings, 1207, test::plain_picks()), "new");
        REQUIRE(built.has_value());
        session.save = std::make_shared<const save::SaveFile>(std::move(*built));
        session.sidecar = save::Sidecar{.mode = save::SidecarMode::modern};
    }

    // Puts the mod into the folder and switches it on, as the window does behind a yes.
    void add(const std::string& script, const std::string& id = "test.script") {
        test::write_mod(root / "mods" / (id + ".ommod"), scripted(script, id));
        for (const app::ModFile& f : app::look_at_mods(options, session).files) {
            if (f.id() == id) {
                session.mods.push_back(id + ":" + f.digits());
                app::allow_script_mark(session, mods::script_mark(*f.read.mod), false);
            }
        }
    }
    // What a new game does with the switched-on mods.
    app::NewModScripts begin(bool alone = true) {
        CHECK(app::take_mods(options, session).empty());
        save::SaveFile game = *session.save;
        auto begun = app::begin_mod_scripts(session, game, alone);
        INFO((begun ? std::string{} : begun.error()));
        REQUIRE(begun.has_value());
        session.save = std::make_shared<const save::SaveFile>(std::move(game));
        session.mod_scripts = begun->scripts;
        session.pending_reports = begun->reports;
        return std::move(*begun);
    }
    void turn() {
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
    }
    [[nodiscard]] std::int64_t count(std::size_t script = 0) const { return session.mod_scripts->at(script).values[0]; }
    [[nodiscard]] std::int64_t money() const {
        const auto state = save::to_turn_state(*session.save, "s");
        REQUIRE(state.has_value());
        return static_cast<std::int32_t>(state->players.u32(0, kTreasury));
    }
    // The bytes of the game, without the name a save was given and the number of its slot (docs/re/formats/save.md,
    // 0x43): a loaded game keeps both, the one that is played on has those of before.
    [[nodiscard]] save::Bytes bytes() const {
        save::SaveFile game = *session.save;
        game.header.description.clear();
        game.header.save_counter = 0;
        auto out = save::serialize_save(game, "state");
        REQUIRE(out.has_value());
        return *out;
    }
};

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
        for (const std::string& text :
             {told, app::mod_load_question(g.session, scripts), app::mod_script_question(g.session, mod->title("en")),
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
        other.mod_scripts[0].replace(other.mod_scripts[0].find(" 1 runs"), 7, " 2 runs");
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
        std::string script;
        for (const char* moment : {"turn_start", "turn_end"}) {
            script += std::format("on('{}', function(e)\n", moment);
            for (int turn = 1; turn <= 8; ++turn) {
                script += std::format("if e.turn == {} then\n", turn);
                for (int n = pick(1, 40); n > 0; --n) {
                    const int who = pick(1, 3);
                    const int whom = who % 3 + 1;
                    switch (pick(0, 5)) {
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
        Game g(std::format("mod-script-random-{}", seed));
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
