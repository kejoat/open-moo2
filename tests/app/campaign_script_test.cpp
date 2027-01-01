// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The script of a campaign in the program (#159) without the player's data: its orders with the real rules, battles, a
// turn that is dropped, saves, the player's yes, and Classic.
#include "../../src/app/src/campaign_script.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <clocale>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/app/src/campaign_boxes.hpp"
#include "../../src/app/src/game_inputs.hpp"
#include "../../src/sim/src/turn_campaign.hpp"
#include "../campaign/campaign_support.hpp"
#include "../new_game_input.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

struct Game {
    fs::path root;
    app::Options options;
    app::Session session;
};

// A new game of three empires from made-up names, whose turns can be played with the real rules.
// `clouds`: its nebulae are large and dense enough to stop a ship.
void running_game(Game& g, const std::string& name, bool clouds = false) {
    const fs::path data = test::make_galaxy_data(name + "-data");
    if (clouds) {
        std::vector<formats::Bytes> pictures(54, test::square_picture(40, 250));
        for (std::size_t k = 0; k < 3; ++k) {
            pictures[k] = test::single_pixel_screen(30, 30, 10);
        }
        test::write_galaxy_file(data / "STARBG.LBX", test::make_lbx(pictures));
    }
    g.root = test::unique_root(name);
    fs::create_directories(g.root / "start");
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(7), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->header.raw[save::kGameModeOffset] = 0;
    parsed->header.raw[save::kDifficultyOffset] = 2;
    parsed->header.stardate_x10 = 35000;
    parsed->header.raw[save::kStardateHighOffset] = 0;
    parsed->header.raw[save::kStardateHighOffset + 1] = 0;
    const fs::path start = g.root / "start" / "START.GAM";
    REQUIRE(save::write_original_save_file(start, *parsed).has_value());
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = g.session.program_mode.emplace(save::SidecarMode::modern);
    g.session.save_dir = g.root / "saves";
    g.options.data_dir = data.string();
    g.options.load = start.string();
    const auto map = app::open_galaxy_map(g.options, g.session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    sim::NewGameSettings settings;
    settings.players = 3;
    settings.galaxy_size = 0;
    settings.tech_level = 1;
    settings.tactical_combat = true;
    auto built = save::build_new_game_save(test::make_input(settings, 1207, test::plain_picks()), "new");
    REQUIRE(built.has_value());
    g.session.save = std::make_shared<const save::SaveFile>(std::move(*built));
}

sim::TurnState state_of(const app::Session& s) {
    auto state = save::to_turn_state(*s.save, "s");
    REQUIRE(state.has_value());
    return std::move(*state);
}

// The star of the empire's first colony.
int home_of(const app::Session& s, int empire) {
    const sim::TurnState state = state_of(s);
    for (int c = 0; c < state.num_colonies; ++c) {
        if (state.colonies.i8(c, 0) == empire) {
            return state.planets.u8(state.colonies.i16(c, 2), 2);
        }
    }
    FAIL("the empire has no colony");
}

std::shared_ptr<const campaign::Package> package_of(const app::Session& s, std::string script,
                                                    const std::string& at_start = {}, const std::string& at_goal = {}) {
    std::string json =
        test::with(test::small_campaign(), ", \"until_turn\": { \"easy\": 30, \"normal\": 20, \"hard\": 10 }", "");
    json = test::with(json, "\"count\": 3 }, \"hold_turns\": 2",
                      "\"count\": 3 }, \"hold_turns\": 2, \"then\": [" + at_goal + "]");
    json = test::with(json, "\"star\": 3", "\"star\": " + std::to_string(home_of(s, 0)));
    json = test::with(json, "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": [");
    json = test::with(
        json, "\"goals\": [",
        R"("designs": [{ "id": "guard", "name": "title", "hull": 3, "armour": 6, "shield": 5, "weapons": [{ "number": 5, "count": 6, "arc": "all" }] }],
"at_start": [)" +
            at_start + "],\n\"goals\": [");
    campaign::PackageFiles files = test::small_files(json);
    files.files.emplace_back("script/main.lua", std::move(script));
    std::ranges::sort(files.files);
    const auto package = campaign::open_package(files);
    if (!package) {
        INFO(campaign::sentences_of(package.error()));
        REQUIRE(package.has_value());
    }
    return *package;
}

// Puts the campaign on the running game, as a new map does; the news of its start.
sim::MissionStep put(app::Session& s, const std::shared_ptr<const campaign::Package>& package) {
    auto game = std::make_shared<save::SaveFile>(*s.save);
    sim::MissionStep first;
    auto prepared =
        app::prepare_campaign_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5), *game, first);
    INFO((prepared ? std::string{} : prepared.error()));
    REQUIRE(prepared.has_value());
    s.save = game;
    s.campaign = *prepared;
    s.sidecar = save::Sidecar{.mode = save::SidecarMode::modern};
    return first;
}

// Why the script stopped, with its line: what the author reads in the log.
std::string fault_in_log(const app::Session& s) {
    if (!s.campaign->script.state.stop) {
        return {};
    }
    for (const std::string& line : log::recent_lines()) {
        if (line.find("main.lua:") != std::string::npos) {
            return line;
        }
    }
    return "stopped, and the log says nothing";
}

void turn(app::Session& s, const sim::TurnHooks& hooks = {}) {
    const std::string error = app::end_turn(s, hooks);
    INFO(error);
    REQUIRE(error.empty());
}

// The bytes of the game: what a script may never touch without an order.
save::Bytes bytes_of(const app::Session& s) {
    auto bytes = save::serialize_save(*s.save, "state");
    REQUIRE(bytes.has_value());
    return *bytes;
}

// A rival whose ship stands over the player's home and attacks every turn.
constexpr std::string_view kSiege =
    R"({ "do": "declare_war", "who": "rival", "whom": "player" }, { "do": "create_ships", "who": "rival", "place": "gate", "design": "guard", "count": 3, "group": "siege", "hold": true })";

}  // namespace

TEST_CASE("campaign script in the program: every order does what it says with the real rules",
          "[app][campaign][script]") {
    Game g;
    running_game(g, "script-orders");
    app::Session& s = g.session;
    const int free_leader = [&s] {
        const sim::TurnState state = state_of(s);
        for (int l = 5; l < 60; ++l) {
            if (state.leaders.u8(l, 0x39) == 0xFF && state.leaders.i8(l, 0x3A) == -1) {
                return l;
            }
        }
        return -1;
    }();
    REQUIRE(free_leader >= 0);
    const std::string leader = std::to_string(free_leader);
    const std::string technology = [&s] {  // one the empire has not
        const sim::TurnState state = state_of(s);
        int t = 60;
        while (state.players.u8(0, 0x117 + t) == 3) {
            ++t;
        }
        return std::to_string(t);
    }();
    const auto package = package_of(s, R"lua(
        local function must(what, name) if not what then error(name) end end
        on("turn_end", function(e)
            if e.turn == 1 then
                money = game.treasury("player")
                must(not game.has_technology("player", )lua" +
                                           technology + R"lua(), "technology before")
                must(game.buildings("player", 35) == 0, "building before")
                must(not game.has_leader("player", )lua" +
                                           leader + R"lua(), "leader before")
                must(act.give_money("player", 777), "money")
                must(act.give_technology("player", )lua" +
                                           technology + R"lua(), "technology")
                must(act.give_building("player", "gate", 35), "building")
                must(act.give_leader("player", )lua" +
                                           leader + R"lua(), "leader")
                must(act.reveal_star("rival", "gate"), "star")
                must(act.set_treaty("player", "rival", "alliance"), "alliance")
                must(act.set_treaty("player", "rival", "trade"), "trade")
                must(act.lock_treaty("player", "rival", 5), "lock")
                must(act.declare_war("player", "third"), "war")
                must(act.change_relation("player", "rival", -20), "relation")
                must(act.end_goal("rich", "failed"), "goal")
                must(act.set_flag("met", true), "flag")
                must(act.add("trust", 2), "counter")
                must(act.message("hello"), "message")
            end
        end)
        on("turn_start", function(e)
            if e.turn == 2 then
                must(game.treasury("player") >= 777, "money after")
                must(game.has_technology("player", )lua" +
                                           technology + R"lua(), "technology after")
                must(game.buildings("player", 35) == 1, "building after")
                must(game.has_leader("player", )lua" +
                                           leader + R"lua(), "leader after")
                must(not act.give_leader("rival", )lua" +
                                           leader + R"lua(), "a leader twice")
                must(game.explored("rival", "gate"), "star after")
                must(game.treaty("player", "rival") == "alliance" and game.treaty("rival", "player") == "alliance", "treaty")
                must(game.in_contact("rival", "player"), "contact")
                must(game.at_war("third", "player"), "war after")
                must(game.goal_state("rich") == "failed", "goal after")
                must(game.flag("met") and game.counter("trust") == 7, "variables")
                must(game.owns_star("player", "gate") and game.systems("player") == 1, "stars")
                must(game.colonies("player") >= 1 and game.population("player") >= 1, "people")
                must(game.fleet_strength("player") > 0 and game.ships_at("player", "gate") > 0, "ships")
            end
        end))lua");
    app::allow_script(s, *package, false);
    (void)put(s, package);
    turn(s);
    REQUIRE(s.campaign);
    INFO(fault_in_log(s));
    CHECK(s.campaign->script.end == campaign::ScriptEnd::none);
    // In the journal like every order of a campaign; the message is marked as words of the campaign.
    CHECK(std::ranges::any_of(s.journal, [](const std::string& l) { return l.find("give_leader") != l.npos; }));
    CHECK(std::ranges::any_of(s.pending_reports,
                              [](const std::string& r) { return r.starts_with("Campaign \"Small\": We, "); }));
    // The game goes on with all of it.
    for (int k = 0; k < 5; ++k) {
        turn(s);
    }
    CHECK(s.campaign->script.end == campaign::ScriptEnd::none);
}

TEST_CASE("campaign script in the program: battles are heard of, also in a turn that is dropped and run again",
          "[app][campaign][script]") {
    const std::string script = R"lua(
        on("battle_start", function(e)
            if e.place ~= "gate" or e.attacker ~= "rival" or e.defender ~= "player" then error("who") end
            if e.turn == 1 and (game.systems("player") ~= 1 or game.ships_at("rival", "gate") ~= 3) then error("the tables are away") end
            act.add("trust", -10)
            act.set_flag("met", true)
            act.give_money("player", 5)
        end)
        on("battle_round", function(e) act.add("trust", 1) end))lua";
    Game a, b, c;
    running_game(a, "script-battle-a");
    running_game(b, "script-battle-b");
    running_game(c, "script-battle-c");
    for (Game* g : {&a, &b, &c}) {
        const auto package = package_of(g->session, script, std::string{kSiege});
        app::allow_script(g->session, *package, false);
        (void)put(g->session, package);
    }
    // The second game leaves its turn in the middle, as a player who quits during a battle, and runs it again.
    struct Left {};
    sim::TurnHooks leave;
    leave.battle_attacked = [](sim::TurnState&, sim::EconomyState&, int, int, int, int) { throw Left{}; };
    int screens = 0;
    for (int n = 0; n < 3; ++n) {
        const auto before = b.session.campaign;
        if (n == 0) {  // later nothing may be left to fight for
            CHECK_THROWS_AS(app::end_turn(b.session, leave), Left);
            CHECK(b.session.campaign == before);
        }
        // A battle on a screen and one without come to the same number of rounds: here AUTO plays it in the hook.
        sim::TurnHooks screen;
        screen.tactical_play = [&](sim::TurnState& ts, sim::TacticalSetup& setup) -> std::optional<int> {
            ++screens;
            const auto rules = app::play_rules(c.session);
            sim::TacticalBattle battle(setup.state, rules->combat, rules->tactical, ts.effect_pictures,
                                       ts.tactical_options);
            battle.on_colony_hits(setup.colony_hits);
            return battle.play(1000).result;
        };
        turn(a.session);
        turn(b.session);
        turn(c.session, screen);
        for (const Game* g : {&a, &b, &c}) {
            INFO(fault_in_log(g->session));
            CHECK(g->session.campaign->script.end == campaign::ScriptEnd::none);
        }
        CHECK(a.session.campaign->state == b.session.campaign->state);
        CHECK(a.session.campaign->script == b.session.campaign->script);
        CHECK(bytes_of(a.session) == bytes_of(b.session));
        CHECK(a.session.campaign->state == c.session.campaign->state);
        CHECK(bytes_of(a.session) == bytes_of(c.session));
        if (n == 0) {
            CHECK(a.session.campaign->state.variables[0] == 1);  // there was a battle
            CHECK(a.session.campaign->state.variables[1] > 0);   // with rounds
        }
    }
    CHECK(screens > 0);
}

TEST_CASE("campaign script in the program: a script that only asks changes no byte of the game",
          "[app][campaign][script]") {
    Game with, without;
    running_game(with, "script-same-a");
    running_game(without, "script-same-b");
    const auto asks = package_of(with.session, R"lua(
        local function look() return game.treasury("player") + game.systems("rival") + game.fleet_strength("third") end
        on("turn_start", look) on("turn_end", look) on("battle_start", look) on("battle_round", look))lua",
                                 std::string{kSiege});
    campaign::PackageFiles plain = asks->files;
    std::erase_if(plain.files, [](const auto& f) { return f.first == "script/main.lua"; });
    plain.files[0].second = test::with(plain.files[0].second, "\"script\": \"script/main.lua\",\n", "");
    const auto none = campaign::open_package(plain);
    REQUIRE(none.has_value());
    app::allow_script(with.session, *asks, false);
    (void)put(with.session, asks);
    (void)put(without.session, *none);
    for (int n = 0; n < 3; ++n) {
        turn(with.session);
        turn(without.session);
        CHECK(bytes_of(with.session) == bytes_of(without.session));
    }
    CHECK(with.session.campaign->script.end == campaign::ScriptEnd::none);
    // A campaign without a script has nothing of one in its save.
    const save::Sidecar sidecar = app::make_sidecar(without.session);
    CHECK(std::ranges::none_of(sidecar.campaign_map, [](const std::string& l) { return l.starts_with("script"); }));
}

TEST_CASE("campaign script in the program: saved and loaded, the same game comes out",
          "[app][campaign][script][saves]") {
    const std::string script = R"lua(
        on("turn_start", function(e) if e.turn == 1 then act.message("hello") end end)
        on("turn_end", function(e)
            act.add("trust", 1)
            act.give_money("player", 10 * e.turn + game.counter("trust"))
            if e.turn == 4 then act.nothing() end
        end))lua";
    Game a, b;
    running_game(a, "script-save-a");
    running_game(b, "script-save-b");
    for (Game* g : {&a, &b}) {
        const auto package = package_of(g->session, script);
        app::allow_script(g->session, *package, false);
        const sim::MissionStep first = put(g->session, package);
        CHECK(first.news.size() == 1);
    }
    const auto load = [&b] {
        REQUIRE(app::save_to_slot(b.session, 3, "script").empty());
        auto map =
            app::load_into_session(b.options, b.session, app::game_save_path(b.session, b.session.save_dir, "SAVE3"));
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        REQUIRE(b.session.campaign);
        CHECK((*map)->name() == "galaxy-map");
    };
    // Before the first turn the texts of the start stand in the save.
    load();
    CHECK(b.session.campaign->script.first_texts == std::vector<std::string>{"hello"});
    REQUIRE(b.session.campaign->opening.size() == 1);
    CHECK(b.session.campaign->opening == a.session.campaign->opening);
    CHECK(b.session.campaign->opening.front().script);
    for (int n = 1; n <= 5; ++n) {
        INFO("turn " << n);
        a.session.pending_reports.clear();
        b.session.pending_reports.clear();
        turn(a.session);
        turn(b.session);
        CHECK(a.session.pending_reports == b.session.pending_reports);
        const bool told = std::ranges::any_of(b.session.pending_reports, [](const std::string& r) {
            return r.find("The script of this campaign was stopped at the end of turn 4") != r.npos;
        });
        CHECK(told == (n == 4));  // once, also after loading
        load();
        CHECK(a.session.campaign->state == b.session.campaign->state);
        CHECK(a.session.campaign->script == b.session.campaign->script);
        CHECK(state_of(a.session).players.u32(0, 0x32) == state_of(b.session).players.u32(0, 0x32));
    }
    CHECK(b.session.campaign->script.end == campaign::ScriptEnd::fault);

    // Saved with other prices and limits: the game is there, without its script, and says so.
    save::SaveFile game = *a.session.save;
    save::Sidecar sidecar = app::make_sidecar(a.session);
    for (std::string& line : sidecar.campaign_map) {
        if (line.starts_with("script ")) {
            line = test::with(line, " " + std::to_string(campaign::kScriptRules) + " runs", " 77 runs");
        }
    }
    std::erase_if(sidecar.campaign_map, [](const std::string& l) { return l.starts_with("script_stop"); });
    CHECK(app::news_reports(a.session, *a.session.campaign, {}).empty());
    const auto older = app::read_campaign_game(a.session, sidecar, game);
    REQUIRE(older.has_value());
    CHECK((*older)->script.ended_now);
    CHECK((*older)->script.end == campaign::ScriptEnd::other_program);
}

TEST_CASE("campaign script in the program: nothing of it runs before the player has said yes",
          "[app][campaign][script]") {
    Game g;
    running_game(g, "script-yes");
    app::Session& s = g.session;
    const auto package = package_of(s, "on('turn_end', function() act.set_flag('met', true) end)");
    CHECK_FALSE(app::script_allowed(s, *package));
    // No map begins, whatever door led here.
    save::SaveFile game = *s.save;
    sim::MissionStep first;
    CHECK_FALSE(
        app::prepare_campaign_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5), game, first)
            .has_value());

    app::allow_script(s, *package, false);
    CHECK(app::script_allowed(s, *package));
    CHECK(s.options.allowed_scripts.empty());  // only for now
    (void)put(s, package);
    REQUIRE(app::save_to_slot(s, 3, "script").empty());

    // The same save on another PC: the question stands before the game, and no turn runs without an answer.
    s.scripts_allowed.clear();
    auto map = app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE3"));
    REQUIRE(map.has_value());
    CHECK((*map)->name() == "campaign-script");
    const auto before = s.save;
    CHECK_FALSE(app::end_turn(s).empty());
    CHECK(s.save == before);
    CHECK(s.campaign->state.variables[0] == 0);

    int written = 0;
    s.remember_options = [&written](const GameOptions&) { ++written; };
    app::allow_script(s, *package, true);
    CHECK(written == 1);
    CHECK(s.options.allowed_scripts.size() == 32);
    s.scripts_allowed.clear();
    CHECK(app::script_allowed(s, *package));  // remembered
    // Another text is another script.
    CHECK_FALSE(app::script_allowed(s, *package_of(s, "on('turn_end', function() act.set_flag('met', false) end)")));
    // The yes is for the text of a script, in whatever campaign it stands.
    campaign::PackageFiles named = package->files;
    named.files[0].second = test::with(named.files[0].second, "test.small", "test.other");
    const auto same_text = campaign::open_package(named);
    REQUIRE(same_text.has_value());
    CHECK(app::script_allowed(s, **same_text));
    std::string marks;
    for (int n = 0; n < 60; ++n) {
        marks = app::with_allowed_script(marks, std::string(30, 'a') + std::to_string(10 + n));
    }
    CHECK(std::ranges::count(marks, ' ') == 39);
    CHECK(marks.ends_with("69"));
}

// --order builds the map anew. That took the question of the load away: the map was there, and the next turn was
// refused with a sentence that asks to load the game again.
TEST_CASE("campaign script in the program: an order of the command line does not take the question away",
          "[app][campaign][script]") {
    Game g;
    running_game(g, "script-order");
    app::Session& s = g.session;
    const auto package = package_of(s, "on('turn_end', function() act.set_flag('met', true) end)");
    app::allow_script(s, *package, false);
    (void)put(s, package);
    REQUIRE(app::save_to_slot(s, 3, "script").empty());
    s.scripts_allowed.clear();
    app::Options load = g.options;
    load.load = app::game_save_path(s, s.save_dir, "SAVE3").string();
    auto first = app::open_galaxy_map(load, s);
    REQUIRE(first.has_value());
    CHECK((*first)->name() == "campaign-script");
    auto map = app::map_behind_orders(load, s);
    REQUIRE(map.has_value());
    CHECK((*map)->name() == "campaign-script");
    // Once he has said yes there is nothing to ask.
    app::allow_script(s, *package, false);
    map = app::map_behind_orders(load, s);
    REQUIRE(map.has_value());
    CHECK((*map)->name() == "galaxy-map");
}

TEST_CASE("campaign script in the program: a start with a broken script says where", "[app][campaign][script]") {
    Game g;
    running_game(g, "script-broken");
    app::Session& s = g.session;
    const auto package = package_of(s, "local a = 1\non('turn_end', function( end)");
    app::allow_script(s, *package, false);
    save::SaveFile game = *s.save;
    sim::MissionStep first;
    const auto begun =
        app::prepare_campaign_map(s, package, campaign::start_run(*package, campaign::Level::normal, 5), game, first);
    REQUIRE_FALSE(begun.has_value());
    INFO(begun.error());
    CHECK(begun.error().find("script/main.lua, line 2: ") != std::string::npos);
}

TEST_CASE("campaign script in the program: the recording takes its turns as they were",
          "[app][campaign][script][saves]") {
    Game g;
    running_game(g, "script-replay");
    app::Session& s = g.session;
    s.comforts.replays = true;
    const auto package =
        package_of(s, "on('turn_end', function(e) act.give_money('player', 11 * e.turn) end)", std::string{kSiege});
    app::allow_script(s, *package, false);
    (void)put(s, package);
    for (int n = 0; n < 3; ++n) {
        turn(s);
    }
    const app::ReplayBytes image = app::replay_image(*s.save);
    auto player = app::ReplayPlayer::open(s);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    CHECK((*player)->problem().empty());
    CHECK((*player)->at_end());
    CHECK(app::replay_image(*(*player)->session().save) == image);
}

TEST_CASE("campaign script in the program: why it stopped, in both languages", "[app][campaign][script]") {
    app::Session s;
    campaign::ScriptRun run{.end = campaign::ScriptEnd::fault};
    for (std::size_t e = 0; e < scripting::kEventCount; ++e) {
        for (const auto fault : {scripting::Fault::error, scripting::Fault::instructions, scripting::Fault::memory}) {
            run.state.stop =
                scripting::ScriptStop{.fault = fault, .event = static_cast<scripting::Event>(e), .turn = 12};
            s.language = Language::english;
            const std::string en = app::script_stopped_text(s, run);
            s.language = Language::german;
            const std::string de = app::script_stopped_text(s, run);
            INFO(en << de);
            CHECK(en.find("turn 12") != std::string::npos);
            CHECK(de.find("Spielzug 12") != std::string::npos);
            CHECK(en.find('{') == std::string::npos);
            CHECK(de.find('{') == std::string::npos);
        }
    }
}

TEST_CASE("campaign script in the program: a PC that cannot run it holds one turn back, not the game",
          "[app][campaign][script][saves]") {
    // Another sign for the decimal point: on such a PC no room for scripts is made.
    const auto comma = [] {
        for (const char* name : {"de-DE", "de_DE.UTF-8", "de_DE.utf8", "de_DE", "fr_FR.UTF-8"}) {
            if (std::setlocale(LC_NUMERIC, name) != nullptr &&
                std::string_view{std::localeconv()->decimal_point} == ",") {
                return true;
            }
        }
        return false;
    };
    struct Back {
        Back() = default;
        Back(const Back&) = delete;
        Back& operator=(const Back&) = delete;
        ~Back() { std::setlocale(LC_ALL, "C"); }
    } back;
    Game g;
    running_game(g, "script-pc");
    app::Session& s = g.session;
    const auto package = package_of(s, "on('turn_end', function() act.set_flag('met', true) end)");
    app::allow_script(s, *package, false);
    (void)put(s, package);
    if (!comma()) {
        SKIP("this system has no language with a decimal comma");
    }
    const auto before = s.save;
    CHECK(app::end_turn(s).find("cannot run the script of the campaign just now") != std::string::npos);
    CHECK(s.save == before);
    CHECK(s.campaign->script.runs());  // on another PC it goes on
    std::setlocale(LC_ALL, "C");
    turn(s);
    CHECK(s.campaign->state.variables[0] == 1);
    // It stays like this: said once more, then the game goes on without the script, also after loading.
    REQUIRE(comma());
    CHECK_FALSE(app::end_turn(s).empty());
    CHECK(app::end_turn(s).find("From now on the game goes on without it") != std::string::npos);
    CHECK(s.campaign->script.gone());
    turn(s);
    REQUIRE(app::save_to_slot(s, 3, "script").empty());
    REQUIRE(app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE3")).has_value());
    CHECK(s.campaign->script.gone());
    turn(s);
}

TEST_CASE("campaign script in the program: whatever a save says about its script, the game goes on",
          "[app][campaign][script][saves]") {
    for (const char* text : {"error('x')", "on(", "while true do end"}) {
        INFO(text);
        Game g;
        running_game(g, "script-hostile");
        app::Session& s = g.session;
        const auto package = package_of(s, "on('turn_end', function() act.set_flag('met', true) end)");
        app::allow_script(s, *package, false);
        (void)put(s, package);
        // The files with another script, and its state as if it had run.
        campaign::PackageFiles files = package->files;
        for (auto& [name, content] : files.files) {
            if (name == "script/main.lua") {
                content = text;
            }
        }
        const auto hostile = campaign::open_package(files);
        REQUIRE(hostile.has_value());
        auto changed = std::make_shared<app::CampaignGame>(*s.campaign);
        changed->package = *hostile;
        changed->run.sha256 = (*hostile)->sha256;
        changed->script.mark = campaign::script_mark(**hostile);
        s.campaign = changed;
        app::allow_script(s, **hostile, false);
        REQUIRE(app::save_to_slot(s, 3, "script").empty());
        REQUIRE(app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE3")).has_value());
        REQUIRE(s.campaign->script.runs());
        int told = 0;
        for (int n = 0; n < 4; ++n) {
            s.pending_reports.clear();
            turn(s);
            told += static_cast<int>(std::ranges::count_if(s.pending_reports, [](const std::string& r) {
                return r.find("The script of this campaign was stopped") != r.npos;
            }));
        }
        CHECK(told == 1);
        CHECK(s.campaign->script.gone());
        CHECK_FALSE(app::campaign_map_ended(s));
        // Nobody is left but the player: the map is won, though none of its goals is reached.
        auto alone = std::make_shared<save::SaveFile>(*s.save);
        auto state = state_of(s);
        state.players.w8(1, 0x24, 1);
        state.players.w8(2, 0x24, 1);
        REQUIRE_FALSE(save::apply_turn_state(*alone, state, "s").has_value());
        s.save = alone;
        turn(s);
        CHECK(s.campaign->state.result == "won");
    }
}

TEST_CASE("campaign script in the program: a victory in the very turn in which the script stops wins the map",
          "[app][campaign][script]") {
    Game g;
    running_game(g, "script-last-turn");
    app::Session& s = g.session;
    const auto rules = app::play_rules(s);
    for (const bool stops : {true, false}) {
        for (const ui::EndingCase ending :
             {ui::EndingCase::council_won_by_self, ui::EndingCase::council_won_by_other}) {
            INFO("stops: " << stops << ", ending " << static_cast<int>(ending));
            const auto package =
                package_of(s, stops ? "on('turn_end', function() error('x') end)" : "on('turn_end', function() end)");
            app::allow_script(s, *package, false);
            (void)put(s, package);
            const std::unique_ptr<app::ScriptedTurn> script = app::ScriptedTurn::of(s);
            REQUIRE(script);
            sim::TurnState state = state_of(s);
            state.council.winner = ending == ui::EndingCase::council_won_by_self ? 0 : 1;
            app::GameEnd end{.over = true, .reason = "the council", .ending = ending};
            const auto done = app::campaign_turn(s, state, end, *rules, script.get());
            REQUIRE(done);
            CHECK_FALSE(end.over);
            CHECK(state.council.winner == -1);
            CHECK(done->after->script.gone() == stops);
            // While the script runs only the goals of the map count, and nobody loses by the council.
            const bool wins = stops && ending == ui::EndingCase::council_won_by_self;
            CHECK(done->after->state.result == (wins ? "won" : ""));
        }
    }
}

TEST_CASE("campaign editor: a goal that counts as reached in a test carries out its orders (#1778)",
          "[app][campaign][editor]") {
    Game g;
    running_game(g, "editor-test-goal");
    app::Session& s = g.session;
    const auto kept = package_of(s, "on('turn_end', function() end)", {},
                                 R"({ "do": "set_flag", "variable": "met", "value": true },
{ "do": "give_money", "who": "player", "amount": 500 })");
    auto package = std::make_shared<campaign::Package>(*kept);
    package->campaign.saving = campaign::Saving::never;  // a test of the editor keeps nothing
    app::allow_script(s, *package, false);
    (void)put(s, package);
    CHECK_FALSE(app::reach_goal_of_test(s));  // no test: the game of a player
    s.editor_test = std::make_shared<const app::EditorTest>(app::EditorTest{.campaign = package->campaign.id});
    constexpr int kTreasury = 0x32;
    const std::uint32_t before = state_of(s).players.u32(0, kTreasury);
    const auto revision = s.revision;
    REQUIRE(app::reach_goal_of_test(s));
    CHECK(s.campaign->state.variables[0] == 1);
    CHECK(state_of(s).players.u32(0, kTreasury) == before + 500);
    CHECK(s.revision != revision);
    CHECK(s.campaign->map_ended());  // the only required goal
    CHECK(s.campaign->state.result == sim::kMissionWon);
}

TEST_CASE(
    "campaign editor: a goal reached in a test that slows foreign ships counts their turns with the nebulae (#2262)",
    "[app][campaign][editor]") {
    constexpr int kStarX = 0x0F, kStarY = 0x11, kOwner = 0x63, kMode = 0x64, kTrip = 0x65, kX = 0x67, kY = 0x69,
                  kFree = 0x6B, kSpeed = 0x6C, kLeft = 0x6D, kWay = 270, kOld = 200;
    Game g;
    running_game(g, "editor-test-nebula", true);
    app::Session& s = g.session;
    const int goal = home_of(s, 0);
    // A ship of empire 1 flies to the player's home, nine parsecs along a row, and one nebula lies in the middle.
    int ship = -1;
    auto game = std::make_shared<save::SaveFile>(*s.save);
    sim::TurnState flying = state_of(s);
    for (int i = 0; i < flying.num_ships; ++i) {
        ship = flying.ships.i8(i, kOwner) == 1 && flying.ships.u8(i, kMode) == 0 ? i : ship;
    }
    REQUIRE(ship >= 0);
    const int x = flying.stars.u16(goal, kStarX), y = flying.stars.u16(goal, kStarY);
    const int from = x > kWay ? x - kWay : x + kWay;
    flying.ships.w8(ship, kMode, 1);
    flying.ships.w16(ship, kTrip, 500 + goal);
    flying.ships.w16(ship, kX, from);
    flying.ships.w16(ship, kY, y);
    flying.ships.w8(ship, kFree, 0);
    flying.ships.w8(ship, kSpeed, 3);
    flying.ships.w8(ship, kLeft, kOld);
    REQUIRE_FALSE(save::apply_turn_state(*game, flying, "s").has_value());
    const auto word = [&game](std::size_t at, int v) {
        game->tail[at - save::kTailOffset] = static_cast<std::uint8_t>(v & 0xFF);
        game->tail[at + 1 - save::kTailOffset] = static_cast<std::uint8_t>(v >> 8);
    };
    word(save::kNebulaOffset, (x + from) / 2 - 60);
    word(save::kNebulaOffset + 2, std::max(y - 60, 0));
    game->tail[save::kNebulaOffset + 4 - save::kTailOffset] = 0;
    game->tail[save::kNebulaCountOffset - save::kTailOffset] = 1;
    s.save = game;

    const auto kept = package_of(s, "on('turn_end', function() end)", {},
                                 R"({ "do": "give_building", "who": "player", "place": "gate", "number": 45 })");
    auto package = std::make_shared<campaign::Package>(*kept);
    package->campaign.saving = campaign::Saving::never;
    app::allow_script(s, *package, false);
    (void)put(s, package);
    s.editor_test = std::make_shared<const app::EditorTest>(app::EditorTest{.campaign = package->campaign.id});
    REQUIRE(app::reach_goal_of_test(s));
    // What the ship needs from here, with the nebula and without.
    const auto needs = [&](bool nebula) {
        sim::TurnState now = state_of(s);
        now.movement_shell.nebulae_asked = true;
        if (nebula) {
            REQUIRE(app::fill_nebulae(s, now).empty());
        }
        int turns = -1;
        const std::string error = sim::run_movement_routine(
            now, *app::play_rules(s), [&](sim::Movement& m) { turns = m.turns_to(ship, goal).value_or(-1); });
        REQUIRE(error.empty());
        return turns;
    };
    REQUIRE(needs(false) < needs(true));
    CHECK(int{state_of(s).ships.u8(ship, kLeft)} == needs(true));
}

TEST_CASE("campaign editor: a goal of a test game tells its messages, and a goal it fails loses the map (#1778)",
          "[app][campaign][editor]") {
    Game g;
    running_game(g, "editor-test-news");
    app::Session& s = g.session;
    const bool fails = GENERATE(false, true);  // whether the reached goal fails the other one
    CAPTURE(fails);
    const auto kept = package_of(s, "on('turn_end', function() end)", {},
                                 fails ? R"({ "do": "end_goal", "goal": "rich", "state": "failed" })"
                                       : R"({ "do": "message", "text": "hello" })");
    auto package = std::make_shared<campaign::Package>(*kept);
    package->campaign.saving = campaign::Saving::never;
    for (campaign::Station& station : package->campaign.stations) {
        for (campaign::Goal& goal : station.map.goals) {
            goal.required = true;  // both
        }
    }
    app::allow_script(s, *package, false);
    (void)put(s, package);
    s.editor_test = std::make_shared<const app::EditorTest>(app::EditorTest{.campaign = package->campaign.id});
    s.pending_reports.clear();
    REQUIRE(app::reach_goal_of_test(s));
    if (fails) {
        CHECK(s.campaign->state.result == sim::kMissionLost);  // as a turn would have it
    } else {
        CHECK_FALSE(s.campaign->map_ended());
        CHECK(std::ranges::any_of(s.pending_reports,
                                  [](const std::string& r) { return r.find("saw") != std::string::npos; }));
    }
}

TEST_CASE("campaign script in the program: one that cannot start is refused before anything is told (#159)",
          "[app][campaign][script]") {
    Game g;
    running_game(g, "script-no-start");
    app::Session& s = g.session;
    const auto package = package_of(s, "this is no program");
    app::allow_script(s, *package, false);
    const auto started = app::start_campaign(g.options, s, package, campaign::Level::normal);
    REQUIRE_FALSE(started.has_value());
    INFO(started.error());
    CHECK(started.error().find("main.lua") != std::string::npos);
    CHECK_FALSE(s.campaign);
}
