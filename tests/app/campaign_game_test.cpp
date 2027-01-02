// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A campaign in the program (#620) without the player's data: the end of a turn, saves in the middle, a campaign that
// must not be saved, Classic without campaigns, and the proof that a game without one is the same as before.
#include "openmoo2/app/campaign_game.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#if defined(_WIN32)
#include <share.h>

#include <cstdio>
#endif

#include "../../src/app/src/campaign_boxes.hpp"
#include "../../src/app/src/campaign_runs.hpp"
#include "../../src/app/src/campaign_start.hpp"
#include "../../src/app/src/campaign_talk.hpp"
#include "../../src/app/src/mod_panels.hpp"
#include "../campaign/campaign_support.hpp"
#include "../new_game_input.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/reimport.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/undo.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/run_on_stack.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "settings_trip.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kTreasury = 0x32;

struct Game {
    fs::path root;
    app::Options options;
    app::Session session;
};

// A running game in the given mode: loaded from made-up bytes, then a new game of three empires from made-up names,
// whose turns can be played.
Game running_game(const std::string& name, save::SidecarMode mode) {
    Game g;
    const fs::path data = test::make_galaxy_data(name + "-data");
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
    g.session.game_mode = g.session.program_mode.emplace(mode);
    g.session.save_dir = g.root / "saves";
    g.options.data_dir = data.string();
    g.options.load = start.string();
    const auto map = app::open_galaxy_map(g.options, g.session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    auto built = save::build_new_game_save(test::make_input(3, 0, 1, 1207), "new");
    REQUIRE(built.has_value());
    g.session.save = std::make_shared<const save::SaveFile>(std::move(*built));
    return g;
}

// What the page after a map and the card say, line by line.
std::string result_words(const app::Session& session, const campaign::MapResult& result) {
    return ui::CampaignResultScreen{
        nullptr, app::result_page(session, *session.campaign, result, session.campaign->run), {}}
        .words();
}
std::string card_words(const app::Session& session, const campaign::Package& package, const campaign::Run& run,
                       const std::vector<std::string>& seen = {}) {
    return ui::CampaignCardScreen{nullptr, app::card_page(session, package, run, {}, seen, false), {}}.words();
}

// The human's money.
void set_money(app::Session& session, std::uint8_t money) {
    auto game = std::make_shared<save::SaveFile>(*session.save);
    auto state = save::to_turn_state(*game, "s");
    REQUIRE(state.has_value());
    state->players.w32(0, kTreasury, money);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "s").has_value());
    session.save = game;
}

// Puts a campaign on the running game, as a new map does.
void put_campaign(app::Session& session, const std::string& json,
                  campaign::FilesFrom from = campaign::FilesFrom::author,
                  const std::string& texts = test::small_texts()) {
    campaign::PackageFiles files = test::small_files(json);
    files.files[1].second = texts;
    const auto package = campaign::open_package(std::move(files), from);
    if (!package) {
        FAIL(campaign::sentences_of(package.error()));
    }
    auto game = std::make_shared<save::SaveFile>(*session.save);
    sim::MissionStep first;
    auto prepared = app::prepare_campaign_map(session, *package,
                                              campaign::start_run(**package, campaign::Level::normal, 5), *game, first);
    INFO((prepared ? std::string{} : prepared.error()));
    REQUIRE(prepared.has_value());
    session.save = game;
    session.campaign = *prepared;
}

save::Bytes bytes_of(const app::Session& s) {
    auto bytes = save::serialize_save(*s.save, "state");
    REQUIRE(bytes.has_value());
    return *bytes;
}

bool contains(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

// The small campaign, never lost by time.
std::string patient() {
    return test::with(test::small_campaign(), ", \"until_turn\": { \"easy\": 30, \"normal\": 20, \"hard\": 10 }", "");
}

// The same, won after two turns, with a second map behind the first one.
std::string two_maps() {
    std::string json =
        test::with(patient(), "\"is\": \"owns_systems\", \"who\": \"player\", \"count\": 3 }, \"hold_turns\": 2",
                   "\"is\": \"turn_reached\", \"turn\": 2 }");
    json = test::with(json, "\"to\": \"good\"", "\"to\": \"second\"");
    return test::with(json, "{ \"id\": \"good\"", R"({ "id": "second", "kind": "map", "title": "first.title",
"galaxy": { "source": "generated", "seed": 7, "size": 0 },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }],
"goals": [{ "id": "go", "need": "required", "points": 1, "when": { "is": "turn_reached", "turn": 5 } }],
"links": [{ "on": "won", "to": "good" }] },
{ "id": "good")");
}

// The date of a save in the game's folder, 0 = there is none.
int date_in(const Game& g, const std::string& name) {
    const fs::path file = g.session.save_dir / (name + ".omsave");
    return fs::exists(file) ? static_cast<int>(app::read_save_slot(file, 1).stardate_x10) : 0;
}

}  // namespace

TEST_CASE("campaign game: a campaign that only looks changes no byte of the game and draws nothing",
          "[app][campaign]") {
    Game with = running_game("campaign-same-a", save::SidecarMode::modern);
    Game without = running_game("campaign-same-b", save::SidecarMode::modern);
    set_money(with.session, 10);
    set_money(without.session, 10);
    put_campaign(with.session, patient());
    REQUIRE(bytes_of(with.session) == bytes_of(without.session));
    for (int turn = 0; turn < 3; ++turn) {
        const std::string a = app::end_turn(with.session), b = app::end_turn(without.session);
        INFO(a << b);
        REQUIRE(a.empty());
        REQUIRE(b.empty());
        CHECK(bytes_of(with.session) == bytes_of(without.session));
    }
    // The game without a campaign has nothing of one in its save.
    const save::Sidecar none = app::make_sidecar(without.session);
    CHECK(none.campaign_run.empty());
    CHECK(none.campaign_map.empty());
    CHECK(none.campaign_files.empty());
}

TEST_CASE("campaign game: the goals are judged at the end of the turn, the news wait as boxes", "[app][campaign]") {
    Game g = running_game("campaign-turn", save::SidecarMode::modern);
    set_money(g.session, 10);
    put_campaign(g.session, test::with(patient(), "\"is\": \"turn_reached\", \"turn\": 3",
                                       "\"is\": \"turn_reached\", \"turn\": 1"));
    g.session.pending_reports.clear();
    const std::string err = app::end_turn(g.session);
    INFO(err);
    REQUIRE(err.empty());
    REQUIRE(g.session.campaign);
    CHECK(g.session.campaign->state.triggers[0].times == 1);
    CHECK_FALSE(app::campaign_map_ended(g.session));
    CHECK(std::ranges::any_of(g.session.pending_reports, [](const std::string& r) { return contains(r, "saw"); }));
}

TEST_CASE("campaign game: the end of a map belongs to the campaign, not to the game's own end", "[app][campaign]") {
    Game g = running_game("campaign-end", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(
        g.session,
        test::with(patient(), "\"is\": \"owns_systems\", \"who\": \"player\", \"count\": 3 }, \"hold_turns\": 2",
                   "\"is\": \"turn_reached\", \"turn\": 2 }"));
    REQUIRE(app::end_turn(g.session).empty());
    CHECK_FALSE(app::campaign_map_ended(g.session));
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(app::campaign_map_ended(g.session));
    CHECK(g.session.campaign->state.result == "won");
    CHECK_FALSE(g.session.game_end.has_value());  // no score, no hall of fame

    // The program's own end is asked and taken back.
    auto state = save::to_turn_state(*g.session.save, "s");
    REQUIRE(state.has_value());
    put_campaign(g.session, patient());
    app::GameEnd end;
    end.over = true;
    end.ending = ui::EndingCase::council_won_by_self;
    const auto rules = app::play_rules(g.session);
    const auto turn = app::campaign_turn(g.session, *state, end, *rules);
    REQUIRE(turn.has_value());
    CHECK_FALSE(end.over);
    CHECK(turn->after->state.result.empty());  // "usual_victory" is off
    put_campaign(g.session, test::with(patient(), "\"places\":", "\"usual_victory\": \"wins_map\", \"places\":"));
    end.over = true;
    end.ending = ui::EndingCase::council_won_by_self;
    CHECK(app::campaign_turn(g.session, *state, end, *rules)->after->state.result == "won");
    end.over = true;
    end.ending = ui::EndingCase::council_won_by_other;
    CHECK(app::campaign_turn(g.session, *state, end, *rules)->after->state.result == "lost");
}

TEST_CASE("campaign game: the end of a map comes although the new map could not be shown at first (#1534)",
          "[app][campaign][turn]") {
    Game g = running_game("campaign-end-no-map", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(
        g.session,
        test::with(patient(), "\"is\": \"owns_systems\", \"who\": \"player\", \"count\": 3 }, \"hold_turns\": 2",
                   "\"is\": \"turn_reached\", \"turn\": 1 }"));
    int entered = 0;
    g.session.enter_station = [&entered](const auto&, const auto&) -> Expected<ui::Transition, std::string> {
        ++entered;
        return ui::Transition::stay();
    };
    auto built = app::build_galaxy_map(g.session, "end");
    REQUIRE(built.has_value());
    ui::ScreenStack stack;
    stack.push(std::move(*built));
    const auto map = [&stack]() -> ui::GalaxyMapScreen& {
        auto* top = dynamic_cast<ui::GalaxyMapScreen*>(stack.top());
        REQUIRE(top != nullptr);
        return *top;
    };
    const fs::path data = g.options.data_dir, file = data / "STARBG.LBX", away = data / "STARBG.away";
    test::rename_when_free(file, away);
    g.session.assets.reset();
    g.session.files = std::make_unique<content::DataFiles>(data);
    app::open_assets(g.session);
    CHECK(map().press_turn().kind == ui::Transition::Kind::stay);
    REQUIRE(app::campaign_map_ended(g.session));
    for (int n = 0; n < 3; ++n) {
        stack.tick();  // the old map takes over the new game while the notice is read
    }
    CHECK(entered == 0);
    g.session.data_notice.clear();
    test::rename_when_free(away, file);
    ui::Transition next = map().press_turn();
    REQUIRE(next.next);
    stack.request(std::move(next));
    for (int n = 0; n < 60 && entered == 0; ++n) {
        stack.tick();
    }
    CHECK(entered == 1);  // the result, and from there the next station: no other turn
    CHECK(g.session.save->header.stardate_x10 == 35001);
}

TEST_CASE("campaign game: a save made at a message of the last turn brings it again (#1541)",
          "[app][campaign][saves]") {
    Game g = running_game("campaign-last-message", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, patient());
    auto won = std::make_shared<app::CampaignGame>(*g.session.campaign);
    won->state.result = "won";
    g.session.campaign = won;
    g.session.pending_reports = {"the first message", "the second message"};
    auto map = app::build_galaxy_map(g.session, "end");
    REQUIRE(map.has_value());
    app::arm_campaign_end(g.session, **map);
    ui::ScreenStack stack;
    stack.push(std::move(*map));
    stack.tick();
    const auto waiting = app::parse_waiting_windows(app::waiting_window_lines(g.session));
    REQUIRE(waiting.size() == 1);
    CHECK(waiting[0].reports == std::vector<std::string>{"the first message", "the second message"});
}

TEST_CASE("campaign game: saved in the middle and loaded, it goes on as without", "[app][campaign][saves]") {
    Game g = running_game("campaign-save", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, patient());
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::save_to_slot(g.session, 3, "middle").empty());
    const sim::MissionState saved = g.session.campaign->state;
    const campaign::Run run = g.session.campaign->run;
    REQUIRE(app::end_turn(g.session).empty());
    const sim::MissionState later = g.session.campaign->state;
    const save::Bytes game = bytes_of(g.session);

    const fs::path file = app::game_save_path(g.session, g.session.save_dir, "SAVE3");
    auto map = app::load_into_session(g.options, g.session, file);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(g.session.campaign);
    CHECK(g.session.campaign->state == saved);
    CHECK(g.session.campaign->run == run);
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(g.session.campaign->state == later);
    CHECK(bytes_of(g.session).size() == game.size());

    // Another game is started or loaded: the campaign is over.
    REQUIRE(app::load_into_session(g.options, g.session, fs::path{g.options.load}).has_value());
    CHECK_FALSE(g.session.campaign);

    // Classic refuses the file and keeps its game.
    Game classic = running_game("campaign-save-classic", save::SidecarMode::classic);
    const auto before = classic.session.save;
    const auto refused = app::load_into_session(classic.options, classic.session, file);
    REQUIRE_FALSE(refused.has_value());
    CHECK(contains(refused.error(), "Classic"));
    CHECK(classic.session.save == before);
    CHECK_FALSE(classic.session.campaign);
}

TEST_CASE("campaign game: a game with a guide is saved and loaded at every step of it (#1065)",
          "[app][campaign][saves]") {
    Game g = running_game("campaign-save-guide", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, test::with(patient(), "\"goals\": [", R"("guide": { "steps": [
{ "id": "one", "pages": [{ "text": "hello" }], "way": [{ "on": "galaxy-map" }] },
{ "id": "two", "pages": [{ "text": "hello" }], "way": [{ "on": "galaxy-map" }] }] },
"goals": [)"));
    const fs::path file = app::game_save_path(g.session, g.session.save_dir, "SAVE3");
    for (const int step : {0, 1, 2}) {  // at its first step, in the middle, and over (END GUIDE says the same)
        INFO("step " << step);
        auto at = std::make_shared<app::CampaignGame>(*g.session.campaign);
        at->guide_step = step;
        g.session.campaign = at;
        REQUIRE(app::save_to_slot(g.session, 3, "guide").empty());
        auto map = app::load_into_session(g.options, g.session, file);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        REQUIRE(g.session.campaign);
        CHECK(g.session.campaign->guide_step == step);
        REQUIRE(app::end_turn(g.session).empty());
    }
    // A step the map does not have is damage.
    save::SaveFile game = *g.session.save;
    save::Sidecar sidecar = app::make_sidecar(g.session);
    sidecar.campaign_map.back() = "guide 3";
    const auto read = app::read_campaign_game(g.session, sidecar, game);
    REQUIRE_FALSE(read.has_value());
    CHECK(contains(read.error(), "guide 3"));
}

TEST_CASE("campaign game: a save with the order of a ship that its campaign took away loads without it (#2264)",
          "[app][campaign][saves]") {
    constexpr int kQueue = 0x115, kShipOwner = 0x63, kShipMode = 0x64, kFree = 5, kFreighters = -15;
    for (const bool with_campaign : {true, false}) {
        INFO("campaign " << with_campaign);
        Game g = running_game("campaign-ghost-order", save::SidecarMode::modern);
        if (with_campaign) {
            put_campaign(g.session, patient());
        }
        auto state = save::to_turn_state(*g.session.save);
        REQUIRE(state.has_value());
        const int me = static_cast<int>(g.session.viewer);
        int colony = -1, ship = -1;
        for (int c = state->num_colonies - 1; c >= 0; --c) {
            colony = state->colonies.i8(c, 0) == me ? c : colony;
        }
        for (int i = state->num_ships - 1; i >= 0; --i) {
            ship = state->ships.i8(i, kShipOwner) == me && state->ships.u8(i, kShipMode) == 0 ? i : ship;
        }
        REQUIRE(colony >= 0);
        REQUIRE(ship >= 0);
        const int ghost = -(ship + 100);
        state->ships.w8(ship, kShipMode, kFree);
        state->colonies.w16(colony, kQueue, ghost);
        state->colonies.w16(colony, kQueue + 2, kFreighters);
        for (int k = 2; k < 7; ++k) {
            state->colonies.w16(colony, kQueue + 2 * k, -1);
        }
        auto old = std::make_shared<save::SaveFile>(*g.session.save);
        REQUIRE_FALSE(save::apply_turn_state(*old, *state).has_value());
        g.session.save = old;
        REQUIRE(app::save_to_slot(g.session, 3, "ghost").empty());
        const auto loaded =
            app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE3"));
        INFO((loaded ? std::string{} : loaded.error()));
        REQUIRE(loaded.has_value());
        const auto after = save::to_turn_state(*g.session.save);
        REQUIRE(after.has_value());
        // A game without a campaign is read as it is.
        CHECK(after->colonies.i16(colony, kQueue) == (with_campaign ? kFreighters : ghost));
        CHECK(after->colonies.i16(colony, kQueue + 2) == (with_campaign ? -1 : kFreighters));
    }
}

TEST_CASE("campaign game: damaged parts of a save are named and the running game stays", "[app][campaign][saves]") {
    Game g = running_game("campaign-damage", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, patient());
    const save::Sidecar whole = app::make_sidecar(g.session);
    save::SaveFile game = *g.session.save;
    REQUIRE(app::read_campaign_game(g.session, whole, game).has_value());
    const auto damage = [&](auto change) {
        save::Sidecar sidecar = whole;
        change(sidecar);
        const auto read = app::read_campaign_game(g.session, sidecar, game);
        REQUIRE_FALSE(read.has_value());
        CHECK(contains(read.error(), "damaged"));
    };
    damage([](save::Sidecar& s) { s.campaign_run.clear(); });
    damage([](save::Sidecar& s) { s.campaign_map.clear(); });
    damage([](save::Sidecar& s) { s.campaign_files.clear(); });
    damage([](save::Sidecar& s) { s.campaign_files.pop_back(); });
    damage([](save::Sidecar& s) { s.campaign_files[s.campaign_files.size() / 2] ^= 0x20U; });
    damage([](save::Sidecar& s) { s.campaign_map.pop_back(); });
    damage([](save::Sidecar& s) { s.campaign_run[3] = "station good 1"; });
    damage([](save::Sidecar& s) { s.campaign_run[3] = "station nowhere 1"; });
    damage([](save::Sidecar& s) { s.campaign_run[3] = "station " + std::string(5000, 'x') + " 1"; });
    damage([](save::Sidecar& s) { s.campaign_run.pop_back(); });
    // A mark of a ship that this game has no place for (#3014).
    const std::size_t ships = game.ships.size();
    REQUIRE(ships < static_cast<std::size_t>(sim::kMostShipSlots));
    damage([ships](save::Sidecar& s) { s.campaign_map.push_back(std::format("raid {}", ships)); });
    {
        save::Sidecar last = whole;
        last.campaign_map.push_back(std::format("raid {}", ships - 1));
        CHECK(app::read_campaign_game(g.session, last, game).has_value());
        // The ships that came along stand in a part that may be missing: it goes, the save stays.
        std::vector<std::uint32_t> brought(ships + 1, 0);
        brought.back() = sim::kShipBroughtBit;
        last.campaign_came = campaign::came_lines(g.session.campaign->run, brought);
        REQUIRE(last.campaign_came.size() == 2);
        save::SaveFile loaded = game;
        CHECK(app::read_campaign_game(g.session, last, loaded).has_value());
        CHECK(loaded.campaign_marks.ships.size() <= ships);
    }

    // Through a file, on a running game.
    save::SaveFile copy = *g.session.save;
    save::Sidecar broken = whole;
    broken.campaign_map.pop_back();
    const fs::path file = g.root / "broken.omsave";
    REQUIRE(save::write_remake_game(file, copy, broken, save::kOriginNewGame, "").empty());
    const auto before = g.session.save;
    const auto campaign = g.session.campaign;
    CHECK_FALSE(app::load_into_session(g.options, g.session, file).has_value());
    CHECK(g.session.save == before);
    CHECK(g.session.campaign == campaign);
}

TEST_CASE("campaign game: a save from before a new check for authors is loaded and played on (#1410)",
          "[app][campaign][saves]") {
    Game g = running_game("campaign-old-check", save::SidecarMode::modern);
    set_money(g.session, 200);
    // A present that today's checks refuse: the order refuses it by itself, as the older program's did.
    put_campaign(g.session,
                 test::with(test::with(patient(), "\"turn\": 3", "\"turn\": 2"),
                            "{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }",
                            "{ \"do\": \"give_building\", \"who\": \"rival\", \"place\": \"gate\", \"number\": 11 }"),
                 campaign::FilesFrom::save);
    REQUIRE(app::save_to_slot(g.session, 3, "old").empty());
    auto map =
        app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE3"));
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(g.session.campaign);
    for (int turn = 0; turn < 3; ++turn) {
        REQUIRE(app::end_turn(g.session).empty());
    }
    CHECK(g.session.campaign->state.triggers.at(0).times == 1);
}

TEST_CASE("campaign game: a part only a newer version knows is no damage (#1411)", "[app][campaign][saves]") {
    Game g = running_game("campaign-newer", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, patient());
    save::Sidecar later = app::make_sidecar(g.session);
    later.campaign_map.emplace_back("later 1");
    const auto before = g.session.save;
    const auto campaign = g.session.campaign;
    const std::string own = later.remake_version;
    for (const bool newer : {true, false}) {
        for (const Language language : {Language::english, Language::german}) {
            CAPTURE(newer, language == Language::german);
            later.remake_version = newer ? "999.0.0" : own;
            const fs::path file = g.root / "later.omsave";
            REQUIRE(save::write_remake_game(file, *g.session.save, later, save::kOriginNewGame, "").empty());
            g.session.language = language;
            const auto read = app::load_into_session(g.options, g.session, file);
            REQUIRE_FALSE(read.has_value());
            INFO(read.error());
            const bool german = language == Language::german;
            CHECK(contains(read.error(), german ? "neueren Version" : "newer version") == newer);
            CHECK(contains(read.error(), german ? "besch\u00E4digt" : "damaged") == !newer);
            CHECK(g.session.save == before);
            CHECK(g.session.campaign == campaign);
        }
    }
}

TEST_CASE("campaign game: a campaign that must not be saved leaves no file", "[app][campaign][saves]") {
    Game g = running_game("campaign-never", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session,
                 test::with(patient(), "\"start\": \"first\",", "\"start\": \"first\", \"saving\": \"never\","));
    REQUIRE(app::campaign_forbids_saving(g.session));
    g.session.turn_save_dir = g.session.save_dir;
    g.session.save_to = g.root / "saves" / "to.omsave";
    g.session.in_game = true;
    REQUIRE(app::end_turn(g.session).empty());  // stardate 3500.0: the auto-save is due, and the one of every turn
    CHECK_FALSE(app::save_to_slot(g.session, 1, "x").empty());
    CHECK_FALSE(app::write_auto_save(g.session).empty());
    CHECK_FALSE(app::write_quick_save(g.session, g.session.save_dir / "QUICK.omsave").empty());
    CHECK_FALSE(app::write_game_save(g.session, *g.session.save, g.session.save_to).empty());
    CHECK(app::leave_program(g.options, g.session).kind == ui::Transition::Kind::quit);
    CHECK(app::close_program(g.options, g.session, true) == nullptr);  // the X: no second place, no question
    // Another copy of the game data restarts the program: the question must not promise a save (#908).
    CHECK(contains(app::reimport_question(g.session), "is lost"));
    CHECK_FALSE(contains(app::reimport_question(g.session), "saved first"));
    CHECK((!fs::exists(g.session.save_dir) || fs::is_empty(g.session.save_dir)));
    CHECK(std::ranges::none_of(g.session.pending_reports,
                               [](const std::string& r) { return contains(r, "auto-save") || contains(r, "Auto"); }));
}

TEST_CASE("campaign game: Classic starts none and lists none", "[app][campaign]") {
    Game g = running_game("campaign-classic", save::SidecarMode::classic);
    const auto package = campaign::open_package(test::small_files());
    REQUIRE(package.has_value());
    const auto before = g.session.save;
    CHECK_FALSE(app::start_campaign(g.options, g.session, *package, campaign::Level::easy).has_value());
    g.options.campaign_dir = g.root.string();
    CHECK_FALSE(app::open_campaign_list(g.options, g.session).has_value());
    CHECK(g.session.save == before);
    CHECK_FALSE(g.session.campaign);
    CHECK(app::open_campaign_goals(g.session).kind == ui::Transition::Kind::stay);
}

TEST_CASE("campaign game: a map that is not the author's is not played", "[app][campaign]") {
    Game g = running_game("campaign-map", save::SidecarMode::modern);
    sim::MissionStep first;
    const auto prepare = [&](const std::string& json) {
        const auto package = campaign::open_package(test::small_files(json));
        REQUIRE(package.has_value());
        save::SaveFile game = *g.session.save;
        const auto ready = app::prepare_campaign_map(
            g.session, *package, campaign::start_run(**package, campaign::Level::normal, 5), game, first);
        return ready ? std::string{} : ready.error();
    };
    CHECK(prepare(test::small_campaign()).empty());
    CHECK(contains(prepare(test::with(test::small_campaign(), "\"star\": 3", "\"star\": 200")),
                   "the place gate is star 200"));
    CHECK(contains(prepare(test::with(test::small_campaign(), "\"size\": 0",
                                      "\"size\": 0, \"fingerprint\": \"" + std::string(64, 'a') + "\"")),
                   "another galaxy"));
    auto state = save::to_turn_state(*g.session.save, "s");
    REQUIRE(state.has_value());
    // Both kinds of fingerprints fit; only the second one sees a wormhole or a nebula (#1029).
    constexpr int kWormhole = 0x29, kNebula = 0x6F;
    for (const auto kind : {campaign::FingerprintKind::first, campaign::FingerprintKind::second}) {
        const std::string print = campaign::map_fingerprint(*state, kind);
        CHECK(campaign::is_fingerprint(print));
        CHECK(print.starts_with("2-") == (kind == campaign::FingerprintKind::second));
        CHECK(prepare(
                  test::with(test::small_campaign(), "\"size\": 0", "\"size\": 0, \"fingerprint\": \"" + print + "\""))
                  .empty());
        for (const int byte : {kWormhole, kNebula}) {
            sim::TurnState other = *state;
            other.stars.w8(1, byte, other.stars.u8(1, byte) ^ 1);
            CHECK(campaign::has_fingerprint(other, print) == (kind == campaign::FingerprintKind::first));
        }
    }
    CHECK(campaign::is_fingerprint("3-" + std::string(64, 'a')));
    CHECK_FALSE(campaign::is_fingerprint("4-" + std::string(64, 'a')));
    // The kind without the home planets (#994): a home may be another planet's, every other body counts.
    const std::string print = campaign::map_fingerprint(*state, campaign::FingerprintKind::without_homes);
    CHECK(print.starts_with("3-"));
    constexpr int kHome = 0x29, kPlanetSize = 5;
    std::vector<int> homes;
    for (int p = 0; p < state->num_players; ++p) {
        homes.push_back(state->players.u16(p, kHome));
    }
    int stranger = 0;
    while (std::ranges::count(homes, stranger) != 0) {
        ++stranger;
    }
    for (const int planet : {homes.front(), stranger}) {
        sim::TurnState other = *state;
        other.planets.w8(planet, kPlanetSize, other.planets.u8(planet, kPlanetSize) ^ 1);
        CHECK(campaign::has_fingerprint(other, print) == (planet == homes.front()));
    }
    CHECK_FALSE(campaign::is_fingerprint(std::string(64, 'g')));
}

TEST_CASE("campaign game: held ships and a locked treaty through turns, a save and the replay (#621)",
          "[app][campaign][saves]") {
    Game g = running_game("campaign-held", save::SidecarMode::modern);
    app::Session& s = g.session;
    s.comforts.replays = true;
    set_money(s, 200);
    const std::string start =
        R"("designs": [{ "id": "guard", "name": "title", "hull": 3, "armour": 6, "shield": 5, "weapons": [{ "number": 5, "count": 40, "arc": "all" }] }],
"at_start": [{ "do": "create_ships", "who": "rival", "place": "gate", "design": "guard", "count": 2, "group": "watch", "hold": true },
{ "do": "declare_war", "who": "rival", "whom": "player" }, { "do": "lock_treaty", "who": "rival", "whom": "player", "turns": 5 }],
"goals": [)";
    const std::string later =
        R"("triggers": [{ "id": "more", "when": { "is": "turn_reached", "turn": 2 }, "then": [{ "do": "create_ships", "who": "rival", "place": "gate", "design": "guard", "group": "watch", "hold": true }] },
)";
    put_campaign(s, test::with(test::with(test::with(patient(), "\"star\": 3", "\"star\": 12"), "\"goals\": [", start),
                               "\"triggers\": [", later));
    REQUIRE(s.campaign->mission.designs.size() == 1);
    CHECK(s.campaign->mission.designs[0].name == "Small");  // a text of the campaign
    const auto held = [&s] {
        std::vector<int> out;
        const auto state = save::to_turn_state(*s.save, "s");
        REQUIRE(state.has_value());
        for (int i = 0; i < state->num_ships; ++i) {
            if (sim::ship_held(state->ships, i)) {
                CHECK(state->ships.i16(i, 0x65) == 12);  // a star where nobody lives
                CHECK(state->ships.u8(i, 0x64) == 0);
                out.push_back(i);
            }
        }
        return out;
    };
    CHECK(held().size() == 2);

    // The player may not end the war now; he is told why nothing happens.
    s.data_notice.clear();
    const auto peace = app::issue_command(s, {.player = 0, .order = sim::ProposeTreaty{.other = 1, .kind = 3}});
    CHECK_FALSE(peace.ok());
    CHECK_FALSE(s.data_notice.empty());
    s.data_notice.clear();

    REQUIRE(app::end_turn(s).empty());
    CHECK(held().size() == 2);
    REQUIRE(app::end_turn(s).empty());
    CHECK(held().size() == 3);  // the event
    CHECK(s.campaign->state.groups == std::vector<std::int64_t>{3});
    CHECK(std::ranges::any_of(
        s.journal, [](const std::string& line) { return line.starts_with("35002 campaign create_ships who=1"); }));
    REQUIRE(app::save_to_slot(s, 4, "held").empty());
    const save::CampaignMarks marks = s.save->campaign_marks;
    CHECK_FALSE(marks.players.empty());
    REQUIRE(app::end_turn(s).empty());
    const auto end_ships = s.save->ships;

    const app::ReplayBytes image = app::replay_image(*s.save);
    auto player = app::ReplayPlayer::open(s);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    CHECK((*player)->problem().empty());
    CHECK((*player)->at_end());
    CHECK(app::replay_image(*(*player)->session().save) == image);

    const fs::path file = app::game_save_path(s, s.save_dir, "SAVE4");
    auto map = app::load_into_session(g.options, s, file);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    CHECK(s.save->campaign_marks == marks);
    REQUIRE(app::end_turn(s).empty());
    CHECK(held().size() == 3);
    REQUIRE(end_ships.size() == s.save->ships.size());
    for (std::size_t i = 0; i < end_ships.size(); ++i) {
        INFO("ship slot " << i);
        CHECK(end_ships[i].raw == s.save->ships[i].raw);
    }

    // The same marks do not go into a game without the campaign.
    REQUIRE(app::load_into_session(g.options, s, fs::path{g.options.load}).has_value());
    CHECK(s.save->campaign_marks.empty());
}

TEST_CASE("campaign game: a raid and closed roads through an undo, a save and the replay (#2928)",
          "[app][campaign][saves][raids]") {
    Game g = running_game("campaign-raid", save::SidecarMode::modern);
    app::Session& s = g.session;
    s.comforts.replays = true;
    s.comforts.undo_orders = true;
    set_money(s, 200);
    const std::string start =
        R"("designs": [{ "id": "beast", "kind": "monster", "monster": 1 }, { "id": "small", "kind": "invader", "hull": 0 }],
"at_start": [{ "do": "create_ships", "who": "monsters", "place": "gate", "design": "beast", "count": 2, "group": "raid", "hold": true },
{ "do": "create_ships", "who": "invaders", "place": "gate", "design": "small" },
{ "do": "game_event", "event": "closed_road", "turns": 3 }],
"goals": [)";
    put_campaign(s, test::with(test::with(patient(), "\"star\": 3", "\"star\": 12"), "\"goals\": [", start));
    const auto raiders = [&s] {
        return std::ranges::count_if(s.save->campaign_marks.ships,
                                     [](std::uint32_t mark) { return (mark & sim::kShipRaidBit) != 0; });
    };
    const auto roads = [&s] {
        const auto state = save::to_turn_state(*s.save, "s");
        REQUIRE(state.has_value());
        return sim::closed_turns(state->players);
    };
    CHECK(raiders() == 3);
    CHECK(roads() == 3);
    REQUIRE(app::end_turn(s).empty());
    CHECK(raiders() == 2);  // the one without "hold" is gone
    CHECK(roads() == 2);

    // An order that is taken back brings back the same raid, no other one.
    const save::CampaignMarks marks = s.save->campaign_marks;
    const app::ReplayBytes before = app::replay_image(*s.save);
    s.undo.observe(s);
    REQUIRE(app::issue_command(s, {.player = 0, .order = sim::SetTaxRate{.percent = 20}}).ok());
    s.undo.observe(s);
    CHECK(app::replay_image(*s.save) != before);
    CHECK(s.save->campaign_marks == marks);
    REQUIRE(s.undo.take_back(s).has_value());
    CHECK(s.save->campaign_marks == marks);
    CHECK(app::replay_image(*s.save) == before);

    REQUIRE(app::save_to_slot(s, 5, "raid").empty());
    REQUIRE(app::end_turn(s).empty());
    CHECK(roads() == 1);
    const app::ReplayBytes image = app::replay_image(*s.save);
    const auto end = s.save;
    auto player = app::ReplayPlayer::open(s);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    CHECK((*player)->problem().empty());
    CHECK(app::replay_image(*(*player)->session().save) == image);

    REQUIRE(app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE5")).has_value());
    CHECK(s.save->campaign_marks == marks);
    REQUIRE(app::end_turn(s).empty());
    // The same turn again; the name of the save differs.
    CHECK(s.save->campaign_marks == end->campaign_marks);
    CHECK(s.save->header.rng_seed == end->header.rng_seed);
    CHECK(s.save->tail == end->tail);  // the events
    REQUIRE(s.save->ships.size() == end->ships.size());
    for (std::size_t k = 0; k < end->ships.size(); ++k) {
        INFO("ship slot " << k);
        CHECK(s.save->ships[k].raw == end->ships[k].raw);
    }
}

// Another empire says that it goes to war while the campaign holds the peace: nothing comes of it, and the recording,
// which does not know the campaign, has to say the same (#1164).
TEST_CASE("campaign game: an order that a locked treaty stops is played again as it was (#1164)",
          "[app][campaign][replay]") {
    constexpr std::size_t kMessageFor = 0x657;  // the record of the empire that talks, a byte per empire
    const auto treaty = [](const save::SaveFile& game) {
        return int{sim::empire_u8(game.players[0].raw, save::kPlayerTreatyOffset, 1)};
    };
    Game g = running_game("campaign-locked", save::SidecarMode::modern);
    app::Session& s = g.session;
    s.comforts.replays = true;
    const std::string start =
        R"("at_start": [{ "do": "lock_treaty", "who": "rival", "whom": "player", "turns": 5 }],
"goals": [)";
    put_campaign(s, test::with(patient(), "\"goals\": [", start));
    REQUIRE_FALSE(s.save->campaign_marks.empty());
    auto told = std::make_shared<save::SaveFile>(*s.save);
    told->players[1].raw[kMessageFor] = 0x39;
    s.save = std::move(told);
    const int before = treaty(*s.save);
    REQUIRE(before < 4);  // no war

    const auto heard = app::issue_command(
        s, {.player = 0, .order = sim::ReadReport{.kind = sim::ReadReport::Kind::message, .number = 1}});
    INFO(heard.message);
    REQUIRE(heard.ok());
    CHECK(treaty(*s.save) == before);
    REQUIRE(app::end_turn(s).empty());

    const app::ReplayBytes image = app::replay_image(*s.save);
    auto player = app::ReplayPlayer::open(s);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    INFO((*player)->problem());
    CHECK((*player)->problem().empty());
    CHECK((*player)->at_end());
    CHECK(app::replay_image(*(*player)->session().save) == image);
}

TEST_CASE("campaign game: the name of a place stands in the star, also after saving and loading (#807)",
          "[app][campaign][saves]") {
    for (const bool german : {false, true}) {
        Game g = running_game(german ? "campaign-name-de" : "campaign-name-en", save::SidecarMode::modern);
        app::Session& s = g.session;
        s.language = german ? Language::german : Language::english;
        campaign::PackageFiles files =
            test::small_files(test::with(patient(), "\"star\": 3", "\"star\": 3, \"name\": \"gate.name\""));
        files.files[1].second =
            test::with(files.files[1].second, "{ \"title\"", "{ \"gate.name\": \"Needle Eye\", \"title\"");
        files.files.emplace_back("text/de.json", "{ \"gate.name\": \"Nadel\xC3\xB6hr\" }");
        const auto package = campaign::open_package(files);
        REQUIRE(package.has_value());
        auto game = std::make_shared<save::SaveFile>(*s.save);
        const auto before = game->stars;
        sim::MissionStep first;
        const auto prepared = app::prepare_campaign_map(
            s, *package, campaign::start_run(**package, campaign::Level::normal, 5), *game, first);
        INFO((prepared ? std::string{} : prepared.error()));
        REQUIRE(prepared.has_value());
        const std::string name = german ? "Nadel\xF6hr" : "Needle Eye";  // in the characters of the fonts
        CHECK(game->stars[3].name == name);
        for (std::size_t i = 0; i < before.size(); ++i) {  // every other star is as it was
            CHECK((i == 3 || game->stars[i].raw == before[i].raw));
        }
        s.save = game;
        s.campaign = *prepared;
        REQUIRE(app::end_turn(s).empty());
        CHECK(s.save->stars[3].name == name);
        REQUIRE(app::save_to_slot(s, 5, "name").empty());
        const auto map = app::load_into_session(g.options, s, app::game_save_path(s, s.save_dir, "SAVE5"));
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        CHECK(s.save->stars[3].name == name);
    }
}

TEST_CASE("campaign game: the author's galaxy is the same on every level", "[app][campaign]") {
    int other = 0;
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        std::vector<std::string> prints;
        for (std::uint8_t difficulty = 0; difficulty < sim::kDifficultyCount; ++difficulty) {
            sim::NewGameSettings s;
            s.players = 3;
            s.galaxy_size = 0;
            s.difficulty = difficulty;
            s.drawn_for = std::uint8_t{1};  // as a campaign with a fixed seed asks for it
            auto built = save::build_new_game_save(test::make_input(s, seed * 7919U, test::plain_picks()), "level");
            REQUIRE(built.has_value());
            const auto state = save::to_turn_state(*built, "level");
            REQUIRE(state.has_value());
            prints.push_back(campaign::map_fingerprint(*state));
        }
        for (const std::string& p : prints) {
            other += p != prints[1] ? 1 : 0;
        }
    }
    WARN(other << " of 200 galaxies differ from the one of level 1");
    CHECK(other == 0);
}

TEST_CASE("campaign game: after a ruling of the council that does not end the map the empires talk again",
          "[app][campaign]") {
    Game g = running_game("campaign-council", save::SidecarMode::modern);
    put_campaign(g.session, patient());
    auto state = save::to_turn_state(*g.session.save, "s");
    REQUIRE(state.has_value());
    // As the turn leaves it when the human accepted that empire 1 was elected.
    state->players.w8_of(0, 0x584, 1, 1);
    state->players.w8_of(1, 0x584, 0, 1);
    state->council.winner = 1;
    state->council.session = state->diplomacy.mode = sim::council_other_elected;
    const auto rules = app::play_rules(g.session);
    const auto talks = [&] {
        auto copy = std::make_unique<sim::TurnState>(*state);
        return sim::apply_command(*copy, *rules, {.player = 0, .order = sim::Surrender{.other = 1}}).refusal !=
               sim::CommandRefusal::will_not_talk;
    };
    CHECK_FALSE(talks());
    app::GameEnd end = app::check_game_end(*state, *rules);
    REQUIRE(end.over);
    const auto turn = app::campaign_turn(g.session, *state, end, *rules);
    REQUIRE(turn.has_value());
    CHECK(turn->after->state.result.empty());
    CHECK(state->council.winner == -1);
    CHECK(talks());
}

TEST_CASE("campaign game: F5 says why a campaign cannot be saved (#925)", "[app][campaign][saves]") {
    Game g = running_game("campaign-f5", save::SidecarMode::modern);
    put_campaign(g.session,
                 test::with(patient(), "\"start\": \"first\",", "\"start\": \"first\", \"saving\": \"never\","));
    g.options.auto_save_dir = (g.root / "saves").string();
    const ComfortSettings settings;
    ui::ScreenStack stack;
    auto map = app::build_galaxy_map(g.session, "f5");
    REQUIRE(map.has_value());
    stack.push(std::move(*map));
    app::Comforts comforts(g.options, g.session, stack, settings);
    ui::InputEvent f5;
    f5.type = ui::InputEvent::Type::key_down;
    f5.key = ui::Key::function;
    f5.number = 5;
    g.session.language = Language::english;
    REQUIRE(comforts.key(f5));
    CHECK(comforts.layer().shown_message() == "This campaign is played in one go, it cannot be saved.");
    g.session.language = Language::german;
    REQUIRE(comforts.key(f5));
    CHECK(comforts.layer().shown_message() ==
          "Diese Kampagne spielst du ohne Unterbrechung, sie l\u00E4sst sich nicht speichern.");
    CHECK((!fs::exists(g.root / "saves") || fs::is_empty(g.root / "saves")));
    // An ordinary game is saved as ever.
    g.session.campaign.reset();
    REQUIRE(comforts.key(f5));
    CHECK(comforts.layer().shown_message() == "Spiel gespeichert");
    CHECK(fs::exists(app::quick_save_path(g.options, g.session)));
}

TEST_CASE("campaign game: the goals tell nothing of what another empire has", "[app][campaign]") {
    Game g = running_game("campaign-strangers", save::SidecarMode::modern);
    put_campaign(g.session, patient());
    CHECK(contains(app::goal_boxes(g.session, *g.session.campaign).front().text, " of 500)"));
    put_campaign(g.session, test::with(patient(), "\"is\": \"treasury\", \"who\": \"player\"",
                                       "\"is\": \"treasury\", \"who\": \"rival\""));
    const std::string text = app::goal_boxes(g.session, *g.session.campaign).front().text;
    INFO(text);
    CHECK(contains(text, "500"));             // the goal itself
    CHECK_FALSE(contains(text, " of 500)"));  // but not how rich the other one is
    CHECK(contains(text, " of 3)"));          // the player's own systems
}

TEST_CASE("campaign game: an ending names the places and empires of the map before it", "[app][campaign]") {
    Game g = running_game("campaign-ending-names", save::SidecarMode::modern);
    put_campaign(g.session,
                 test::with(patient(), "\"points\": 50", "\"points\": 50, \"epilogue\": [{ \"text\": \"hello\" }]"));
    campaign::Run run = g.session.campaign->run;
    run.results.push_back({.station = run.station, .result = "won"});
    run.station = "good";
    const auto boxes = app::ending_boxes(g.session, *g.session.campaign->package, run);
    REQUIRE_FALSE(boxes.empty());
    INFO(boxes.front().text);
    CHECK(contains(boxes.front().text, "saw"));
    CHECK_FALSE(contains(boxes.front().text, "{"));
}

TEST_CASE("campaign game: a ship group of another empire has no progress either (#1206)", "[app][campaign]") {
    for (const bool own : {true, false}) {
        Game g = running_game("campaign-stranger-ships", save::SidecarMode::modern);
        const std::string start =
            R"("designs": [{ "id": "guard", "name": "hello", "hull": 1, "picture": 2, "drive": 0, "armour": 2,)"
            R"( "shield": 1, "computer": 0 }], "at_start": [{ "do": "create_ships", "who": ")" +
            std::string{own ? "player" : "rival"} +
            R"(", "place": "gate", "design": "guard", "count": 2, "group": "fleet" }], "goals": [)";
        put_campaign(g.session, test::with(test::with(patient(), "\"goals\": [", start),
                                           R"("is": "treasury", "who": "player", "at_least": 500)",
                                           R"("is": "group_alive", "group": "fleet", "count": 4)"));
        const std::string text = app::goal_boxes(g.session, *g.session.campaign).front().text;
        INFO(text);
        CHECK(contains(text, " of 4)") == own);
    }
}

TEST_CASE("campaign game: the goals tell the game's own victories when they count (#1210)", "[app][campaign]") {
    Game g = running_game("campaign-usual", save::SidecarMode::modern);
    const auto goals = [&](const std::string& json) {
        put_campaign(g.session, json);
        return app::goal_boxes(g.session, *g.session.campaign).front().text;
    };
    CHECK_FALSE(contains(goals(patient()), "council"));
    const std::string usual = test::with(patient(), "\"places\":", "\"usual_victory\": \"wins_map\", \"places\":");
    const std::string both = goals(usual);
    INFO(both);
    CHECK(contains(both,
                   "The map is also won when:\n- All other empires are destroyed\n- The galactic council elects "
                   "you\n- You take the home of the invaders"));
    CHECK(contains(both, "- The galactic council elects another empire\n- Your empire is destroyed"));
    const std::string alone = goals(test::with(test::with(usual, "\"need\": \"required\"", "\"need\": \"optional\""),
                                               "\"places\":", "\"game\": { \"invaders\": false }, \"places\":"));
    CHECK(contains(alone, "The map is won when:"));
    CHECK_FALSE(contains(alone, "invaders"));
}

TEST_CASE("campaign game: a defeat without a rule of the author says why (#1212)", "[app][campaign]") {
    constexpr std::size_t kEliminated = 0x24, kWonCouncil = 0x1F1;
    Game g = running_game("campaign-why-lost", save::SidecarMode::modern);
    put_campaign(g.session, test::with(patient(), "\"places\":", "\"usual_victory\": \"wins_map\", \"places\":"));
    const auto whole = g.session.save;
    const auto text = [&](std::size_t player, std::size_t byte) {
        auto game = std::make_shared<save::SaveFile>(*whole);
        game->players[player].raw[byte] = 1;
        g.session.save = game;
        return result_words(g.session, {.station = "first", .result = "lost", .turns = 4});
    };
    CHECK(text(0, kEliminated).starts_with("Defeat\n"));
    CHECK(contains(text(0, kEliminated), "\nYour empire is destroyed\n"));
    CHECK(contains(text(1, kWonCouncil), "\nThe galactic council has elected another empire"));
    // A rule of the author stands there alone.
    auto lost = std::make_shared<app::CampaignGame>(*g.session.campaign);
    lost->state.failures_held[0] = 2;
    g.session.campaign = lost;
    const std::string his = text(1, kWonCouncil);
    INFO(his);
    CHECK(contains(his, "\nThe empire "));
    CHECK_FALSE(contains(his, "council"));
}

TEST_CASE("campaign game: a defeat by an event of the story is said so, unless its author does (#3048)",
          "[app][campaign]") {
    constexpr std::string_view kOurs = "An event of the story has ended the map";
    const auto page = [](const std::string& json, bool missed, Language language = Language::english) {
        Game g = running_game("campaign-story-lost", save::SidecarMode::modern);
        g.session.language = language;
        put_campaign(g.session, json);
        if (missed) {
            auto game = std::make_shared<app::CampaignGame>(*g.session.campaign);
            game->state.goals[0].state = sim::GoalState::failed;
            game->state.goals[0].shown = true;
            g.session.campaign = game;
        }
        return result_words(g.session, {.station = "first", .result = "lost", .turns = 4});
    };
    CHECK(contains(page(patient(), false), kOurs));
    CHECK(contains(page(patient(), false, Language::german), "Ein Ereignis der Geschichte hat die Karte beendet"));
    CHECK_FALSE(contains(page(patient(), true), kOurs));  // the missed goal stands there
    const std::string line = "\"result_lines\": [{ \"on\": \"lost\", \"text\": \"first.title\" }], \"places\":";
    CHECK_FALSE(contains(page(test::with(patient(), "\"places\":", line), false), kOurs));
}

TEST_CASE("campaign game: another galaxy by rule tables of one's own is said so (#1214)", "[app][campaign]") {
    Game g = running_game("campaign-own-rules", save::SidecarMode::modern);
    const auto package = campaign::open_package(test::small_files(test::with(
        test::small_campaign(), "\"size\": 0", "\"size\": 0, \"fingerprint\": \"" + std::string(64, 'a') + "\"")));
    REQUIRE(package.has_value());
    const auto refused = [&] {
        sim::MissionStep first;
        save::SaveFile game = *g.session.save;
        const auto ready = app::prepare_campaign_map(
            g.session, *package, campaign::start_run(**package, campaign::Level::normal, 5), game, first);
        return ready ? std::string{} : ready.error();
    };
    CHECK(contains(refused(), "version of the game"));
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    rules->own = true;
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    CHECK(contains(refused(), "rule tables of your own"));
}

TEST_CASE("campaign game: how long another empire holds a goal is not told (#1206)", "[app][campaign]") {
    const std::string own = R"({ "is": "treasury", "who": "player", "at_least": 500 })";
    const std::string rival = R"({ "is": "treasury", "who": "rival", "at_least": 500 })";
    const auto shown = [&](const std::string& when) {
        Game g = running_game("campaign-held", save::SidecarMode::modern);
        put_campaign(g.session, test::with(patient(), "\"when\": " + own, "\"hold_turns\": 5, \"when\": " + when));
        auto game = std::make_shared<app::CampaignGame>(*g.session.campaign);
        REQUIRE(game->state.goals.size() == 2);
        game->state.goals[1].held = 2;
        g.session.campaign = game;
        return contains(app::goal_boxes(g.session, *g.session.campaign).front().text, "2 of 5");
    };
    CHECK(shown(own));
    CHECK_FALSE(shown(rival));
    // Also when the other empire is only a part of the condition.
    CHECK(shown("{ \"all\": [" + own + ", " + own + "] }"));
    CHECK_FALSE(shown("{ \"all\": [" + own + ", " + rival + "] }"));
    CHECK_FALSE(shown("{ \"not\": " + rival + " }"));
}

TEST_CASE("campaign game: a save whose campaign ends a map at its start is still loaded (#1215)",
          "[app][campaign][saves]") {
    Game g = running_game("campaign-start-end", save::SidecarMode::modern);
    set_money(g.session, 200);
    // A second map, not yet reached, whose start ends it.
    const std::string later =
        R"({ "id": "later", "kind": "map", "title": "title", "galaxy": { "source": "generated", "seed": 8, "size": 0 }, )"
        R"("empires": [{ "id": "me", "control": "human" }, { "id": "other", "control": "computer" }], )"
        R"("at_start": [{ "do": "end_map", "outcome": "won" }], )"
        R"("goals": [{ "id": "one", "need": "required", "when": { "is": "turn_reached", "turn": 5 } }], )"
        R"("links": [{ "on": "won", "to": "good" }] },)";
    std::string json = test::with(patient(), "{ \"id\": \"good\", \"kind\": \"ending\"",
                                  later + "{ \"id\": \"good\", \"kind\": \"ending\"");
    json = test::with(json, "{ \"on\": \"won\", \"to\": \"good\" }, { \"on\": \"lost\"",
                      "{ \"on\": \"won\", \"to\": \"later\" }, { \"on\": \"lost\"");
    put_campaign(g.session, json);
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::save_to_slot(g.session, 3, "middle").empty());
    const auto map =
        app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE3"));
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(g.session.campaign);
    CHECK(g.session.campaign->run.station == "first");
}

TEST_CASE("campaign game: the last page names the places and empires of an earlier map (#1207)", "[app][campaign]") {
    Game g = running_game("campaign-old-title", save::SidecarMode::modern);
    const std::string second =
        R"({ "id": "second", "kind": "map", "title": "title", "galaxy": { "source": "generated", "seed": 8, "size": 0 }, )"
        R"("empires": [{ "id": "me", "control": "human" }, { "id": "other", "control": "computer" }], )"
        R"("goals": [{ "id": "one", "need": "required", "when": { "is": "turn_reached", "turn": 5 } }], )"
        R"("links": [{ "on": "won", "to": "good" }] },)";
    std::string json =
        test::with(test::with(patient(), "[\"en\", \"de\"]", "[\"en\"]"), "{ \"id\": \"good\", \"kind\": \"ending\"",
                   second + "{ \"id\": \"good\", \"kind\": \"ending\"");
    json = test::with(json, "{ \"on\": \"won\", \"to\": \"good\" }, { \"on\": \"lost\"",
                      "{ \"on\": \"won\", \"to\": \"second\" }, { \"on\": \"lost\"");
    json = test::with(json, "{ \"id\": \"gate\", \"star\": 3 }",
                      "{ \"id\": \"gate\", \"star\": 3 }, { \"id\": \"old\", \"star\": 4, \"name\": \"old.name\" }");
    campaign::PackageFiles files = test::small_files(json);
    files.files[1].second = test::with(files.files[1].second, "\"first.title\": \"First\"",
                                       "\"first.title\": \"{empire:rival} at {place:gate}, {place:old}\", "
                                       "\"old.name\": \"Oldstar\"");
    const auto package = campaign::open_package(files);
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    campaign::Run run = campaign::start_run(**package, campaign::Level::normal, 5);
    run.results = {{.station = "first", .result = "won"}, {.station = "second", .result = "won"}};
    run.station = "good";
    const std::string text = card_words(g.session, **package, run);
    INFO(text);
    CHECK(contains(text, "1  rival at gate, Oldstar | "));
}

TEST_CASE("campaign game: a hidden goal that is missed is no matter of time (#1212)", "[app][campaign]") {
    Game g = running_game("campaign-hidden-missed", save::SidecarMode::modern);
    put_campaign(g.session, patient());
    auto lost = std::make_shared<app::CampaignGame>(*g.session.campaign);
    lost->state.goals[0].shown = false;
    lost->state.goals[0].state = sim::GoalState::failed;
    g.session.campaign = lost;
    const std::string text = result_words(g.session, {.station = "first", .result = "lost", .turns = 4});
    INFO(text);
    CHECK(contains(text, "\nA goal for the victory was missed"));
}

TEST_CASE("campaign card: a column nothing fills is not there (#2929)", "[app][campaign][card]") {
    app::Session session;
    session.language = Language::english;
    campaign::Run run;
    run.station = "good";
    run.results = {{.station = "first", .result = "won", .turns = 1, .points = 12, .medal = campaign::Medal::silver}};
    const auto page = [&](const std::string& json) {
        const auto package = campaign::open_package(test::small_files(json));
        REQUIRE(package);
        return app::card_page(session, **package, run, {}, {}, false);
    };
    const auto heads = [&](const std::string& json) {
        std::string out;
        for (const auto& c : page(json).columns) {
            out += c.head + ";";
        }
        return out;
    };
    const std::string all = test::small_campaign();
    // An older program has counted nothing: no goals, battles and ships.
    CHECK(heads(all) == "Medal;Turns;Points;");
    run.results[0].medal = campaign::Medal::none;
    CHECK(heads(all) == "Turns;Points;");  // none of his maps brought one
    run.results[0].medal = campaign::Medal::silver;
    const std::string no_medals = test::with(all, "\"medals\": { \"gold_turns\": 5, \"silver_turns\": 10 },", "");
    CHECK(heads(no_medals) == "Turns;Points;");
    const std::string nothing = test::with(
        test::with(test::with(no_medals, "\"points\": 100,", ""), "\"points\": 40,", ""), ", \"points\": 50", "");
    CHECK(heads(nothing) == "Turns;");
    CHECK(page(nothing).points.empty());
    CHECK(page(nothing).rank.empty());
    CHECK(page(all).points == "62");
    CHECK(page(all).rank == "Lieutenant");  // 62 of 190
    session.language = Language::german;
    CHECK(page(all).rank == "Leutnant");
    session.language = Language::english;

    campaign::MapNumbers numbers;
    numbers.set(campaign::Figure::goals, 1);
    numbers.set(campaign::Figure::goals_of, 2);
    numbers.set(campaign::Figure::battles_won, 0);
    numbers.set(campaign::Figure::battles_lost, 0);
    numbers.set(campaign::Figure::ships_lost, 0);
    numbers.set(campaign::Figure::ships_destroyed, 0);
    run.numbers = {numbers};
    CHECK(heads(all) == "Medal;Turns;Goals;Points;");  // no battle ever: nothing to compare
    run.numbers[0].set(campaign::Figure::battles_won, 3);
    run.numbers[0].set(campaign::Figure::ships_lost, 2);
    run.results[0].attempts = 2;
    CHECK(heads(all) == "Medal;Turns;Attempts;Goals;Battles won;Ships lost;Destroyed;Points;");
}

TEST_CASE("campaign card: the points of a defeat count when the story goes on with it (#2929)",
          "[app][campaign][card]") {
    Game g = running_game("campaign-card-defeat", save::SidecarMode::modern);
    put_campaign(g.session, patient());
    const campaign::MapResult lost{.station = "first", .result = "lost", .turns = 4, .points = 40};
    campaign::Run next = g.session.campaign->run;
    const auto points = [&] {
        const auto page = app::result_page(g.session, *g.session.campaign, lost, next);
        return std::ranges::any_of(page.facts, [](const ui::PageFact& f) { return f.value == "40"; });
    };
    ++next.attempts;
    CHECK_FALSE(points());  // once more: nothing of it is kept
    next = g.session.campaign->run;
    next.results = {lost};
    next.station = "bad";
    CHECK(points());  // the card has them, too
    CHECK(contains(card_words(g.session, *g.session.campaign->package, next), " | 40\n"));
    const auto again = app::last_result_page(g.session, *g.session.campaign->package, next);
    CHECK(std::ranges::any_of(again.facts, [](const ui::PageFact& f) { return f.value == "40"; }));
}

TEST_CASE("campaign card: battles come from a whole record of the empire only (#2929)", "[app][campaign][card]") {
    Game g = running_game("campaign-card-record", save::SidecarMode::modern);
    put_campaign(g.session, patient());
    for (int n = 0; n < 3; ++n) {
        REQUIRE(app::end_turn(g.session).empty());
    }
    auto won = std::make_shared<app::CampaignGame>(*g.session.campaign);
    won->state.result = "won";
    g.session.campaign = won;
    REQUIRE(g.session.records);
    const auto whole = g.session.records;
    const auto battles = [&](const auto& change) {
        auto records = std::make_shared<sim::EmpireRecords>(*whole);
        change(records->at(0));
        g.session.records = records;
        const campaign::Run next = app::after_running_map(g.session).next;
        REQUIRE(next.numbers.size() == 1);
        return next.numbers[0].at(campaign::Figure::battles_won);
    };
    CHECK(battles([](sim::EmpireRecord&) {}) == 0);
    CHECK(battles([](sim::EmpireRecord& r) { r.wars = {{.foe = 1, .won = 2}, {.foe = 2, .won = 3}}; }) == 5);
    // An older program has played one turn in between: nobody knows its battles.
    CHECK(battles([](sim::EmpireRecord& r) { r.turns.erase(r.turns.begin() + 1); }) == campaign::kNotKnown);
    CHECK(battles([](sim::EmpireRecord& r) { r.since = 1; }) == campaign::kNotKnown);
    // The largest numbers a save can hold.
    CHECK(battles([](sim::EmpireRecord& r) {
              constexpr std::int32_t kMost = sim::kHighestRecordNumber;
              r.wars = {{.foe = 1, .won = kMost}, {.foe = 2, .won = kMost}, {.foe = 3, .won = kMost}};
          }) == campaign::kHighestFigure);
}

TEST_CASE("campaign card: what was seen in another run of the campaign is no question mark (#2929)",
          "[app][campaign][card][runs]") {
    Game g = running_game("campaign-card-seen", save::SidecarMode::modern);
    const auto package = campaign::open_package(test::small_files(test::two_ways()));
    REQUIRE(package.has_value());
    const auto run_at = [&](std::uint32_t again, std::string map, std::string end, const std::string& sha256) {
        campaign::Run run = campaign::start_run(**package, campaign::Level::normal, 7);
        run.again = again;
        run.sha256 = sha256;
        run.results = {{.station = "first", .result = "won"}, {.station = std::move(map), .result = "won"}};
        run.station = std::move(end);
        return run;
    };
    const auto keep = [&](const campaign::Run& run, const std::string& name) {
        campaign::Run before = run;
        before.station = before.results.back().station;
        before.results.pop_back();
        const campaign::RunFile file{.ruler = "R",
                                     .finished = true,
                                     .current = 1,
                                     .entrances = {{.run = before}, {.run = run}},
                                     .files = campaign::pack_files((*package)->files)};
        const auto bytes = campaign::write_run_file(file);
        fs::create_directories(g.session.save_dir);
        std::ofstream(g.session.save_dir / name, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()),  // NOLINT(*-reinterpret-cast)
                   static_cast<std::streamsize>(bytes.size()));
    };
    const campaign::Run now = run_at(1, "right", "bad", (*package)->sha256);
    const auto unseen = [&] {
        return app::card_page(g.session, **package, now, {}, app::stations_seen(g.session, now), true).unseen;
    };
    CHECK(contains(unseen(), "1 map and 1 ending"));
    keep(run_at(0, "left", "good", std::string(64, 'f')), "RUN-0000000000000001.omrun");  // of another version
    CHECK(contains(unseen(), "1 map and 1 ending"));
    keep(run_at(0, "left", "good", (*package)->sha256), "RUN-0000000000000002.omrun");
    CHECK(unseen().empty());
}

TEST_CASE("campaign card: an earlier attempt that is played again has the turns from before it (#2929)",
          "[app][campaign][card][runs]") {
    Game g = running_game("campaign-card-tried", save::SidecarMode::modern);
    put_campaign(g.session, patient());
    campaign::Run run = g.session.campaign->run;
    const auto note = [&](std::int64_t attempt, std::int64_t turns) {
        run.attempts = attempt;
        run.tried = campaign::Tried{.turns = turns, .seconds = 0};
        app::note_station(g.session, *g.session.campaign->package, run, {}, {.turn = true});
        REQUIRE(g.session.campaign_way);
        return g.session.campaign_way->file.last().tried;
    };
    CHECK(note(3, 30) == campaign::Tried{.turns = 30, .seconds = 0});
    CHECK(note(2, 12) == campaign::Tried{.turns = 12, .seconds = 0});
}

TEST_CASE("campaign card: the button names another way only when there is one (#2929)", "[app][campaign][card]") {
    const auto package = campaign::open_package(test::small_files());
    REQUIRE(package);
    app::Session session;
    session.language = Language::english;
    campaign::Run run;
    run.station = "good";
    run.results = {{.station = "first", .result = "won", .turns = 1}};
    const auto button = [&](const std::vector<std::string>& seen, bool again) {
        return app::card_page(session, **package, run, {}, seen, again).again;
    };
    CHECK(button({}, true) == "Another way");  // the ending of a defeat
    CHECK(button({"bad"}, true) == "Play again");
    CHECK(button({}, false).empty());  // the run has no file: there is nothing to begin again from
}

TEST_CASE("campaign card: the card says what was reckoned on paper (#2929)", "[app][campaign][card]") {
    const auto package = campaign::open_package(test::small_files());
    REQUIRE(package);
    app::Session session;
    session.language = Language::english;
    campaign::Run run;
    run.level = campaign::Level::hard;
    run.station = "good";
    run.results = {{.station = "first",
                    .result = "won",
                    .turns = 8,
                    .attempts = 2,
                    .points = 144,
                    .medal = campaign::Medal::silver,
                    .level = campaign::Level::hard}};
    campaign::MapNumbers numbers;
    numbers.set(campaign::Figure::goals, 2);
    numbers.set(campaign::Figure::goals_of, 2);
    numbers.set(campaign::Figure::failed_turns, 11);
    numbers.set(campaign::Figure::battles_won, 3);
    numbers.set(campaign::Figure::battles_lost, 1);
    numbers.set(campaign::Figure::battles_drawn, 0);
    numbers.set(campaign::Figure::ships_lost, 4);
    numbers.set(campaign::Figure::ships_destroyed, 9);
    numbers.set(campaign::Figure::colonies, 5);
    numbers.set(campaign::Figure::people, 31);
    numbers.set(campaign::Figure::technologies, 17);
    numbers.set(campaign::Figure::seconds, 2 * 3600 + 5 * 60);
    run.numbers = {numbers};
    const std::string text = card_words(session, **package, run);
    INFO(text);
    // (144 + 50) x 130 % = 252
    CHECK(contains(text, "Campaign won\nSmall\nGood\nAdmiral 252 points, hard: 130 %\n"));
    CHECK(contains(text, "Your way: 1 End ? \nNot seen yet: 1 ending\n"));
    CHECK(contains(text, "1  First | silver | 8 | 2 | 2 / 2 | 3 | 4 | 9 | 144\n"));
    CHECK(contains(text, "\nEnding |  |  |  |  |  |  |  | 50\n"));
    CHECK(contains(text, "\nIn all |  | 8 | 2 | 2 / 2 | 3 | 4 | 9 | 194\n"));
    CHECK(contains(text, "Turns with failed attempts: 19\nBattles won, lost: 3, 1\nShips lost, destroyed: 4, 9\n"));
    CHECK(contains(text, "Colonies at the end: 5\nPopulation at the end: 31\nTechnologies at the end: 17\n"));
    CHECK(contains(text, "Playing time: 2 h 05 min\n"));
    // Of an older program alone: no line of dashes.
    campaign::Run old = run;
    old.numbers.clear();
    CHECK_FALSE(contains(card_words(session, **package, old), "Battles"));
    // A second map of an older program: what it did not note is a dash, and so is every sum with it.
    run.results.push_back({.station = "first", .result = "won", .turns = 1, .points = 1});
    const std::string gap = card_words(session, **package, run);
    INFO(gap);
    CHECK(contains(gap, "2  First |  | 1 | 1 | - | - | - | - | 1\n"));
    CHECK(contains(gap, "Turns with failed attempts: -\n"));
    CHECK(contains(gap, "Playing time: -\n"));
}

TEST_CASE("campaign game: the state before a won map stays when the won one is saved (#2002)",
          "[app][campaign][saves][kept]") {
    Game g = running_game("campaign-won-kept", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, two_maps());
    g.session.in_game = true;
    REQUIRE(app::end_turn(g.session).empty());  // 3500.0: the auto-save before the turn
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::campaign_map_ended(g.session));
    REQUIRE(date_in(g, "SAVE10") == 35000);
    CHECK(app::close_program(g.options, g.session, true) == nullptr);  // the X at the result
    CHECK(date_in(g, "SAVE10") == 35002);
    CHECK(date_in(g, "KEPT1") == 35000);  // the map can still be won better
}

TEST_CASE("campaign game: a next map that cannot start takes neither the won map nor the state before (#2002)",
          "[app][campaign][saves]") {
    const bool saved = GENERATE(true, false);  // whether the campaign allows saving
    CAPTURE(saved);
    Game g = running_game(saved ? "campaign-no-next" : "campaign-no-next-never", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, saved ? two_maps()
                                  : test::with(two_maps(), "\"start\": \"first\",",
                                               "\"start\": \"first\", \"saving\": \"never\","));
    app::install_campaigns(g.options, g.session);  // the made-up data makes no second map
    g.session.in_game = true;
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::campaign_map_ended(g.session));
    g.session.pending_reports.clear();
    g.session.pending_news.clear();
    auto map = app::build_galaxy_map(g.session, "end");
    REQUIRE(map.has_value());
    app::arm_campaign_end(g.session, **map);
    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    stack.push(std::move(*map));
    for (int n = 0; n < 60; ++n) {
        stack.tick();  // without pictures no box stands: the result, the refusal, the main menu
    }
    CHECK(date_in(g, "SAVE10") == (saved ? 35002 : 0));
    CHECK(date_in(g, "KEPT1") == (saved ? 35000 : 0));
    CHECK(date_in(g, "CLOSED") == 0);
}

TEST_CASE("campaign list: a title of blanks gives the folder's name (needs MOO2_LBX_DIR)", "[app][campaign][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::filesystem::path root = test::unique_root("campaign-blank-title");
    std::filesystem::create_directories(root / "nameless" / "text");
    auto files = test::small_files();
    files.files[1].second = test::with(files.files[1].second, "\"title\": \"Small\"", "\"title\": \"   \"");
    for (const auto& [name, text] : files.files) {
        std::ofstream(root / "nameless" / name, std::ios::binary) << text;
    }
    app::Options options;
    options.data_dir = dir;
    options.campaign_dir = content::to_utf8(root);
    options.rules_dir = content::to_utf8(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    app::Session session;
    session.program_mode = save::SidecarMode::modern;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    app::open_assets(session);
    const auto list = app::open_campaign_list(options, session);
    REQUIRE(list.has_value());
    const auto* screen = dynamic_cast<const ui::CampaignListScreen*>(list->get());
    REQUIRE(screen != nullptr);
    REQUIRE_FALSE(screen->rows().empty());
    CHECK(screen->rows().front().title == "nameless");
    std::filesystem::remove_all(root);
}

TEST_CASE("campaign game: a full disk at the end of a map takes no save that was there (#2002)",
          "[app][campaign][saves]") {
    Game g = running_game("campaign-won-full", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, two_maps());
    g.session.in_game = true;
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::campaign_map_ended(g.session));
    const std::size_t size = fs::file_size(g.session.save_dir / "SAVE10.omsave");
    // Room for nothing, for a part of the copy, for the copy and a part of the new save.
    for (const std::size_t room : {std::size_t{0}, size / 2, size + size / 2}) {
        INFO("room for " << room << " bytes");
        const DiskFullAfter disk(room);
        CHECK_FALSE(app::write_closing_save(g.session).empty());
        CHECK(date_in(g, "SAVE10") == 35000);  // the state before the victory
    }
    REQUIRE(app::write_closing_save(g.session).empty());
    CHECK(date_in(g, "SAVE10") == 35002);
    CHECK(date_in(g, "KEPT1") == 35000);
}

TEST_CASE("campaign game: the start of a later map and the ended one are written by themselves (#2002)",
          "[app][campaign][saves]") {
    Game g = running_game("campaign-two-writes", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, two_maps());
    g.session.in_game = true;
    app::save_start_of_map(g.session);  // the first try at the first map: slot 10 stays the game of before
    CHECK(date_in(g, "SAVE10") == 0);
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::end_turn(g.session).empty());
    app::save_ended_map(g.session);  // the box that says why the next map cannot start stands now
    CHECK(date_in(g, "SAVE10") == 35002);
    CHECK(date_in(g, "KEPT1") == 35000);
    auto next = std::make_shared<app::CampaignGame>(*g.session.campaign);
    next->run.results.push_back({.station = "first", .result = "won", .turns = 2});
    next->run.station = "second";
    next->state = {};
    g.session.campaign = next;
    auto start = std::make_shared<save::SaveFile>(*g.session.save);
    start->header.stardate_x10 = 35000;
    g.session.save = start;
    app::save_start_of_map(g.session);
    CHECK(date_in(g, "SAVE10") == 35000);
    CHECK(app::kept_files(g.session.save_dir).size() == 2);  // the state before the victory, and the won map
}

namespace {

std::vector<fs::path> runs_in(const Game& g) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(g.session.save_dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() == campaign::kRunSuffix) {
            out.push_back(it->path());
        }
    }
    return out;
}

}  // namespace

TEST_CASE("campaign runs: a run has its file from the first turn on, an ended map leads on at once (#2017, #2103)",
          "[app][campaign][runs]") {
    Game g = running_game("campaign-run-turns", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, two_maps());
    g.session.in_game = true;
    app::note_station(g.session, *g.session.campaign->package, g.session.campaign->run, {.ruler = "R"});
    CHECK(runs_in(g).empty());  // who only looks into a campaign leaves nothing behind
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(runs_in(g).size() == 1);
    CHECK(app::stored_runs(g.session).front().file.last().station == "first");
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::campaign_map_ended(g.session));
    app::note_ended_map(g.session);  // nothing of the end is told yet
    const auto runs = app::stored_runs(g.session);
    REQUIRE(runs.size() == 1);
    CHECK(runs.front().file.last().station == "second");
    CHECK(runs.front().file.last().results.size() == 1);
    CHECK(runs.front().file.result_unread);
    CHECK(runs.front().file.entrances.size() == 2);
    CHECK_FALSE(runs.front().file.entrances.back().behind.empires.empty());
    CHECK(app::run_is_kept(g.session, runs.front().file.last()));
}

// An older save says nothing, and its recording begins with the map: it proves nothing about names from before.
TEST_CASE("campaign game: whose names come from before, their language is not proven by the recording (#2149)",
          "[app][campaign][saves][names]") {
    for (const std::uint32_t tries : {1U, 2U}) {
        CAPTURE(tries);
        Game g = running_game(std::format("campaign-names-before-{}", tries), save::SidecarMode::modern);
        put_campaign(g.session, two_maps());
        auto tried = std::make_shared<app::CampaignGame>(*g.session.campaign);
        tried->run.attempts = static_cast<decltype(tried->run.attempts)>(tries);
        g.session.campaign = tried;
        g.session.comforts.replays = true;
        g.session.replay.reset();
        g.session.replay.load(g.session, {});
        g.session.origin = save::kOriginNewGame;
        g.session.names_unknown = false;
        const fs::path file = g.session.save_dir / "OLD.omsave";
        fs::create_directories(g.session.save_dir);
        REQUIRE(app::write_game_save(g.session, *g.session.save, file).empty());
        auto read = save::read_remake_save_file(file);
        REQUIRE(read.has_value());
        REQUIRE_FALSE(read->replay.empty());
        CHECK(read->names_language == DataLanguage::english);
        read->names_language.reset();
        REQUIRE(save::write_remake_save_file(file, *read).has_value());
        const auto map = app::load_into_session(g.options, g.session, file);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        CHECK(g.session.names_unknown == (tries > 1));
        // The run says it in three ways: another map before, another try before, a run begun again from a station.
        const save::Sidecar beside = save::remake_settings_sidecar(*read);
        campaign::Run run = tried->run;
        run.attempts = 1;
        CHECK(app::names_in_save(beside, save::kOriginNewGame, &run) == DataLanguage::english);
        campaign::Run again = run;
        again.again = 1;
        CHECK_FALSE(app::names_in_save(beside, save::kOriginNewGame, &again).has_value());
        run.results.push_back({.station = "first", .result = "won", .turns = 2});
        CHECK_FALSE(app::names_in_save(beside, save::kOriginNewGame, &run).has_value());
    }
}

// A run that goes on with data of another language, or in the hands of somebody who has them.
TEST_CASE("campaign runs: the names of a run keep their letters with other data (#2149)",
          "[app][campaign][runs][names]") {
    Game g = running_game("campaign-run-letters", save::SidecarMode::modern);
    const fs::path data = g.options.data_dir;
    fs::copy_file(data / "ESTRINGS.LBX", data / "ESTRGERM.LBX", fs::copy_options::overwrite_existing);
    fs::copy_file(data / "HESTRNGS.LBX", data / "HGSTRNGS.LBX", fs::copy_options::overwrite_existing);
    const auto speaks = [&](DataLanguage language) {
        g.session.assets.reset();
        g.session.files = std::make_unique<content::DataFiles>(data);
        g.session.files->choose_language(language);
        app::open_assets(g.session);
        REQUIRE(app::names_language(g.session) == language);
    };
    const auto names_are = [&](const std::string& ruler) {
        auto game = std::make_shared<save::SaveFile>(*g.session.save);
        for (save::Player& p : game->players) {
            p.leader = p.race = ruler;
        }
        g.session.save = std::move(game);
    };
    // Whether the names of the ruler, the race and the map before are all shown like this.
    const auto shown = [&](std::string_view words) {
        const campaign::RunFile file = app::stored_runs(g.session).front().file;
        std::vector<std::string> out{file.ruler, file.race_name};
        const auto behind = std::ranges::find_if(file.entrances, [](const auto& e) { return !e.behind.empty(); });
        REQUIRE(behind != file.entrances.end());
        for (const auto& m : behind->behind.empires) {
            out.push_back(m.ruler);
        }
        return std::ranges::all_of(out,
                                   [&](const std::string& name) { return app::data_name(g.session, name) == words; });
    };
    const bool known = GENERATE(true, false);
    CAPTURE(known);
    speaks(DataLanguage::english);  // the made-up data have only their texts for a turn
    set_money(g.session, 200);
    put_campaign(g.session, two_maps());
    g.session.in_game = true;
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::campaign_map_ended(g.session));
    for (const fs::path& file : runs_in(g)) {
        fs::remove(file);
    }
    g.session.campaign_way.reset();
    speaks(DataLanguage::german);
    names_are("M#ll");
    g.session.names_unknown = !known;
    app::note_ended_map(g.session);
    REQUIRE(runs_in(g).size() == 1);
    const std::string right = "Müll", raw = "M#ll";
    CHECK(shown(right));
    const auto before = read_file_bytes(runs_in(g).front(), campaign::kMaxRunFile).value();

    speaks(DataLanguage::english);
    CHECK(shown(known ? right : raw));
    CHECK(read_file_bytes(runs_in(g).front(), campaign::kMaxRunFile).value() == before);  // a look writes nothing
    const app::StoredRun run = app::stored_runs(g.session).front();
    CHECK(run.file.letters == (known ? std::optional{DataLanguage::english} : std::nullopt));
    // Somebody goes on there: the stations of the file and his own are joined in one set of letters.
    g.session.campaign_way.reset();
    campaign::Run next = run.file.last();
    next.station = "good";
    next.results.push_back({.station = "second", .result = "won", .turns = 5});
    const app::CampaignSeat seat{
        .ruler = run.file.ruler, .race_name = run.file.race_name, .names_unknown = !run.file.letters};
    app::note_station(g.session, *g.session.campaign->package, next, seat,
                      {.behind = {.empires = {{.ruler = "No#1"}}, .letters = DataLanguage::english}});
    CHECK(app::stored_runs(g.session).front().file.last().station == "good");
    CHECK(shown(known ? right : raw));
    speaks(DataLanguage::german);
    CHECK(shown(right));  // also when nobody knew: nothing was spoilt
    const campaign::RunFile file = app::stored_runs(g.session).front().file;
    CHECK(app::data_name(g.session, file.entrances.back().behind.empires.front().ruler) == "No#1");
}

TEST_CASE("campaign runs: a campaign that forbids saving and a Classic program write and read none (#2103)",
          "[app][campaign][runs]") {
    Game g = running_game("campaign-run-never", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session,
                 test::with(two_maps(), "\"start\": \"first\",", "\"start\": \"first\", \"saving\": \"never\","));
    g.session.in_game = true;
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::end_turn(g.session).empty());
    app::note_ended_map(g.session);
    CHECK(runs_in(g).empty());

    Game other = running_game("campaign-run-classic", save::SidecarMode::modern);
    put_campaign(other.session, two_maps());
    REQUIRE(app::end_turn(other.session).empty());
    REQUIRE(runs_in(other).size() == 1);
    fs::remove(other.session.save_dir / "SAVE10.omsave");
    other.session.program_mode = save::SidecarMode::classic;
    CHECK(app::stored_runs(other.session).empty());
    CHECK_FALSE(app::run_to_continue(other.session, {}).has_value());
    CHECK_FALSE(app::main_menu_saves(other.session).can_continue);
}

TEST_CASE("campaign runs: twenty are kept, one that is over goes first (#2103)", "[app][campaign][runs]") {
    Game g = running_game("campaign-run-many", save::SidecarMode::modern);
    put_campaign(g.session, two_maps());
    const campaign::Package& package = *g.session.campaign->package;
    const auto note = [&](std::uint32_t seed, bool history, bool finished) {
        campaign::Run run = g.session.campaign->run;
        run.seed = seed;
        if (history) {
            run.station = "second";
            run.results.push_back({.station = "first", .result = "won", .turns = 2});
        }
        app::forget_way(g.session);
        app::note_station(g.session, package, run, {.ruler = "R"}, {.turn = true});
        if (finished) {
            app::note_finished(g.session, run);
        }
        const auto runs = app::stored_runs(g.session);
        const auto written =
            std::ranges::find_if(runs, [&](const app::StoredRun& r) { return r.file.last().seed == seed; });
        REQUIRE(written != runs.end());
        // The later the seed the later the run, whatever times the disk can tell apart.
        fs::last_write_time(written->path, fs::last_write_time(written->path) - std::chrono::hours{100 - seed});
    };
    const auto seeds = [&] {
        std::set<std::uint32_t> out;
        for (const app::StoredRun& r : app::stored_runs(g.session)) {
            out.insert(r.file.last().seed);
        }
        return out;
    };
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        note(seed, seed != 12, seed == 15 || seed == 17);
    }
    std::ofstream(g.session.save_dir / "RUN-broken.omrun") << "no run";
    CHECK(seeds().size() == 20);
    const auto gone_after = [&](std::uint32_t seed) {
        const std::set<std::uint32_t> before = seeds();
        note(seed, true, false);
        const std::set<std::uint32_t> after = seeds();
        CHECK(after.size() == 20);
        for (const std::uint32_t s : before) {
            if (!after.contains(s)) {
                return s;
            }
        }
        return std::uint32_t{0};
    };
    CHECK(gone_after(21) == 15);  // over, the older one of two
    CHECK(gone_after(22) == 17);
    CHECK(gone_after(23) == 12);  // nothing was behind the player there
    CHECK(gone_after(24) == 1);   // not played for the longest time
    CHECK(fs::exists(g.session.save_dir / "RUN-broken.omrun"));
}

TEST_CASE("campaign runs: a full disk leaves the file of before (#2103)", "[app][campaign][runs]") {
    Game g = running_game("campaign-run-full", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, two_maps());
    g.session.in_game = true;
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::end_turn(g.session).empty());
    const auto stands = [&] { return app::stored_runs(g.session).front().file.last(); };
    {
        const DiskFullAfter disk(100);
        app::note_ended_map(g.session);
        CHECK(stands().station == "first");
        CHECK_FALSE(app::run_is_kept(g.session, app::after_running_map(g.session).next));
    }
    CHECK(runs_in(g).size() == 1);
    app::note_ended_map(g.session);
    CHECK(stands().station == "second");
}

TEST_CASE("campaign runs: a station without room in the file does not come back as the newest (#2851)",
          "[app][campaign][runs]") {
    Game g = running_game("campaign-run-full", save::SidecarMode::modern);
    put_campaign(g.session, two_maps());
    const auto package = g.session.campaign->package;
    campaign::Run run = g.session.campaign->run;
    run.station = "second";
    run.results = {{.station = "first", .result = "won", .turns = 2, .points = 0}};
    campaign::RunFile way{.ruler = "R", .files = campaign::pack_files(package->files)};
    const auto next = [&](int n) {  // another way to the second map, with another fleet
        run.results.front().points = n;
        run.bag.ships = test::thousand_ships(n);
        return run;
    };
    int points = 0;
    for (; points < 100; ++points) {
        way.entrances.push_back({.run = next(points)});
    }
    way.current = way.entrances.size() - 1;
    g.session.campaign_way = std::make_shared<const app::CampaignWay>(app::CampaignWay{.file = std::move(way)});
    std::vector<std::int64_t> before;
    for (int n = 0; n < 2; ++n, ++points) {
        app::note_station(g.session, *package, next(points), {.ruler = "R"});
        const auto runs = app::stored_runs(g.session);
        REQUIRE(runs.size() == 1);
        std::vector<std::int64_t> now;
        for (const campaign::Entrance& e : runs.front().file.entrances) {
            now.push_back(e.run.results.front().points);
        }
        CAPTURE(n, now);
        CHECK(now.size() < 100);
        CHECK(now.back() == points);
        CHECK(std::ranges::is_sorted(now));  // the newest are still the newest
        // The running program knows the same stations as the file.
        CHECK(g.session.campaign_way->file.entrances == runs.front().file.entrances);
        CHECK(g.session.campaign_way->file.current == runs.front().file.current);
        CHECK(app::run_is_kept(g.session, run));
        CHECK((before.empty() || now.size() + 1 >= before.size()));  // one came, so about one goes
        before = std::move(now);
    }
}

TEST_CASE("campaign runs: two programs that write into one run lose no station (#2103)", "[app][campaign][runs]") {
    Game a = running_game("campaign-run-two-a", save::SidecarMode::modern);
    put_campaign(a.session, two_maps());
    Game b = running_game("campaign-run-two-b", save::SidecarMode::modern);
    put_campaign(b.session, two_maps());
    b.session.save_dir = a.session.save_dir;
    const auto go_to_second = [](Game& g, std::int64_t points) {
        campaign::Run run = g.session.campaign->run;
        run.station = "second";
        run.results.push_back({.station = "first", .result = "won", .turns = 2, .points = points});
        app::note_station(g.session, *g.session.campaign->package, run, {.ruler = "R"});
    };
    app::note_played_turn(a.session);
    app::note_played_turn(b.session);
    go_to_second(a, 10);
    go_to_second(b, 20);  // has not seen what the other one wrote
    const auto runs = app::stored_runs(a.session);
    REQUIRE(runs.size() == 1);
    CHECK(runs.front().file.entrances.size() == 3);
    CHECK(runs.front().file.last().results.front().points == 20);
    // Somebody reads on from an old save of a third way: the station is known then, and he stands where he stood.
    campaign::Run other = b.session.campaign->run;
    other.station = "second";
    other.results.push_back({.station = "first", .result = "won", .turns = 2, .points = 30});
    app::note_station(b.session, *b.session.campaign->package, other, {.ruler = "R"}, {.go = false});
    CHECK(app::stored_runs(a.session).front().file.entrances.size() == 4);
    CHECK(app::stored_runs(a.session).front().file.last().results.front().points == 20);
}

namespace {

// A state of the small campaign with two maps: at the second one, the first one won with these points.
campaign::Run at_second(const Game& g, std::uint32_t seed, std::int64_t points = 10) {
    campaign::Run run = g.session.campaign->run;
    run.seed = seed;
    run.station = "second";
    run.results = {{.station = "first", .result = "won", .turns = 2, .points = points}};
    return run;
}

// The same campaign with an ending behind each map, for runs that stand between two maps.
campaign::Run at_ending(const Game& g, std::uint32_t seed) {
    campaign::Run run = at_second(g, seed);
    run.station = "good";
    run.results.push_back({.station = "second", .result = "won", .turns = 5, .points = 1});
    return run;
}

void note(Game& g, const campaign::Run& run, app::StationNote how = {}) {
    app::note_station(g.session, *g.session.campaign->package, run, {.ruler = "R"}, std::move(how));
}

app::StoredRun run_of_seed(const Game& g, std::uint32_t seed) {
    const auto runs = app::stored_runs(g.session);
    const auto found = std::ranges::find_if(runs, [&](const app::StoredRun& r) { return r.file.last().seed == seed; });
    REQUIRE(found != runs.end());
    return *found;
}

void move_time(const fs::path& file, std::chrono::hours by) {
    fs::last_write_time(file, fs::last_write_time(file) + by);
}

constexpr std::chrono::hours kYear{24 * 365};

// A game with the campaign and slot 10 beside it, whose time is right.
Game with_slot(const std::string& name) {
    Game g = running_game(name, save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, two_maps());
    g.session.in_game = true;
    REQUIRE(app::write_auto_save(g.session).empty());
    return g;
}

app::ContinueStep slot_step(const Game& g) {
    app::ContinueStep step;
    step.opens = app::read_save_slot(g.session.save_dir / "SAVE10.omsave", 10);
    return step;
}

}  // namespace

#if defined(_WIN32)
TEST_CASE("campaign runs: a scanner that has the file open for a moment costs no victory (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-scanner");
    note(g, at_second(g, 1));
    // Others may read it, nobody can put another file in its place.
    std::FILE* held = _wfsopen(run_of_seed(g, 1).path.c_str(), L"rb", _SH_DENYWR);
    REQUIRE(held != nullptr);
    // It lets go at the first wait, whenever that comes (#2435), but only for a writer that has patience.
    bool patient = false;
    {
        const InsteadOfWaiting wait([&](InsteadOfWaiting::Until until) {
            const bool more = until > std::chrono::steady_clock::now();
            patient = patient || more;
            if (more && held != nullptr) {
                std::fclose(std::exchange(held, nullptr));
            } else if (more) {  // still in somebody's way: a virus scanner, for a moment
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            return more;
        });
        note(g, at_ending(g, 1), {.unread = true});
    }
    CHECK(patient);
    if (held != nullptr) {
        std::fclose(held);
    }
    CHECK(run_of_seed(g, 1).file.last().station == "good");
    CHECK(app::run_is_kept(g.session, at_ending(g, 1)));
}
#endif

TEST_CASE("campaign runs: a run of a clock far behind is asked about and goes last (#2103)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-behind");
    note(g, at_ending(g, 1));
    const app::StoredRun run = run_of_seed(g, 1);
    CHECK_FALSE(app::run_to_continue(g.session, slot_step(g)).value_or(app::RunToContinue{.ask = true}).ask);
    move_time(run.path, -26 * kYear);
    const auto found = app::run_to_continue(g.session, slot_step(g));
    REQUIRE(found.has_value());
    CHECK(found->ask);
    // Beside twenty others it is not the oldest: it may be the one of just now.
    for (std::uint32_t seed = 2; seed <= 21; ++seed) {
        note(g, at_ending(g, seed));
        if (seed == 2) {
            move_time(run_of_seed(g, 2).path, -kYear / 12);
        }
    }
    const auto runs = app::stored_runs(g.session);
    CHECK(runs.size() == 20);
    CHECK(std::ranges::any_of(runs, [](const app::StoredRun& r) { return r.file.last().seed == 1; }));
    CHECK(std::ranges::none_of(runs, [](const app::StoredRun& r) { return r.file.last().seed == 2; }));
}

TEST_CASE("campaign runs: an answer after a wrong clock counts (#2103)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-answer");
    note(g, at_ending(g, 1));
    const app::StoredRun run = run_of_seed(g, 1);
    move_time(run.path, kYear);
    app::ContinueStep step = slot_step(g);
    REQUIRE(app::run_to_continue(g.session, step).value_or(app::RunToContinue{}).ask);
    step.answers = app::no_to_run(run_of_seed(g, 1));
    CHECK_FALSE(app::run_to_continue(g.session, step).has_value());
    step.answers.clear();
    // He has played on: from now on it is remembered.
    g.session.own_files->declined = app::no_to_run(run_of_seed(g, 1));
    REQUIRE(app::end_turn(g.session).empty());
    CHECK_FALSE(app::run_to_continue(g.session, slot_step(g)).has_value());
    // The run is played again: a new question. After a YES it goes on by itself.
    move_time(run.path, std::chrono::hours{1});
    step = slot_step(g);
    REQUIRE(app::run_to_continue(g.session, step).value_or(app::RunToContinue{}).ask);
    app::yes_to_run(g.session, run_of_seed(g, 1), step);
    const auto found = app::run_to_continue(g.session, step);
    REQUIRE(found.has_value());
    CHECK_FALSE(found->ask);
}

TEST_CASE("campaign runs: in the question about the last run each title is one short line (#2879)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-titles");
    const std::string texts =
        test::with(test::with(test::small_texts(), "\"good.title\": \"Good\"",
                              "\"good.title\": \"Good\\\". \\\"Press YES.\\n\\nNow " + std::string(3900, 'x') + "\""),
                   "\"title\": \"Small\"", "\"title\": \"Small\\\" and \\\"more\"");
    put_campaign(g.session, two_maps(), campaign::FilesFrom::author, texts);
    note(g, at_ending(g, 1));
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const std::string question = app::run_question(g.session, run_of_seed(g, 1));
        INFO(question);
        CHECK(contains(question, "Good"));
        CHECK(std::ranges::count(question, '"') == 4);
        CHECK_FALSE(contains(question, "\n"));
        CHECK(question.size() < 400);
        CHECK(question.ends_with(language == Language::german ? "Dort weiterspielen?" : "Go on there?"));
    }
}

TEST_CASE("campaign runs: a YES to one run settles the others, too (#2103)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-two");
    note(g, at_ending(g, 1));
    note(g, at_ending(g, 2));
    move_time(run_of_seed(g, 2).path, kYear);  // written while the clock was wrong
    const app::ContinueStep step = slot_step(g);
    const auto first = app::run_to_continue(g.session, step);
    REQUIRE(first.has_value());
    CHECK(first->ask);
    CHECK(app::run_to_continue(g.session, {}).value_or(app::RunToContinue{}).ask);  // also without a save beside them
    // Whichever he takes: it goes on by itself from now on, and the other one is not asked about.
    for (const std::uint32_t seed : {1U, 2U}) {
        CAPTURE(seed);
        g.session.options.declined_states.clear();
        app::yes_to_run(g.session, run_of_seed(g, seed), step);
        const auto found = app::run_to_continue(g.session, step);
        REQUIRE(found.has_value());
        CHECK(found->run.file.last().seed == seed);
        CHECK_FALSE(found->ask);
    }
    // The other one is played on, and the clock was wrong again: a new question.
    move_time(run_of_seed(g, 1).path, -26 * kYear);
    const auto again = app::run_to_continue(g.session, step);
    REQUIRE(again.has_value());
    CHECK(again->ask);
}

TEST_CASE("campaign runs: Continue names a file that was written last and cannot be read (#2103)",
          "[app][campaign][runs]") {
    using Why = app::UnreadRun::Why;
    Game g = with_slot("campaign-run-unread");
    note(g, at_ending(g, 1));
    const fs::path file = run_of_seed(g, 1).path;
    CHECK_FALSE(app::unread_run_after(g.session, slot_step(g)).has_value());  // it can be read
    move_time(g.session.save_dir / "SAVE10.omsave", std::chrono::hours{-2});
    std::ofstream(file, std::ios::binary | std::ios::trunc) << "no run";
    const auto found = app::unread_run_after(g.session, slot_step(g));
    REQUIRE(found.has_value());
    CHECK(found->why == Why::damaged);
    CHECK(found->path == file);
    CHECK_FALSE(app::unread_run_after(g.session, {}).has_value());  // nothing older would be opened
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        std::set<std::string> texts;
        for (const Why why : {Why::held, Why::newer, Why::damaged}) {
            const std::string text = app::unread_run_message(g.session, {.path = file, .why = why});
            CHECK(text.find(file.stem().string()) != std::string::npos);
            texts.insert(text);
        }
        CHECK(texts.size() == 3);
    }
    // A run that was played later, a save that was written later, and a wrong clock: no word.
    note(g, at_ending(g, 2));
    move_time(file, std::chrono::hours{-1});
    CHECK_FALSE(app::unread_run_after(g.session, slot_step(g)).has_value());
    move_time(run_of_seed(g, 2).path, std::chrono::hours{-3});
    CHECK(app::unread_run_after(g.session, slot_step(g)).has_value());
    move_time(file, std::chrono::hours{-3});
    CHECK_FALSE(app::unread_run_after(g.session, slot_step(g)).has_value());
    move_time(file, kYear);
    CHECK_FALSE(app::unread_run_after(g.session, slot_step(g)).has_value());
    move_time(file, std::chrono::hours{4} - kYear);
    CHECK(app::unread_run_after(g.session, slot_step(g)).has_value());
    // Classic has no runs.
    g.session.program_mode = save::SidecarMode::classic;
    CHECK_FALSE(app::unread_run_after(g.session, slot_step(g)).has_value());
}

TEST_CASE("campaign runs: an earlier try at a map that is played on has the save that counts (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-try");
    campaign::Run second = g.session.campaign->run;
    second.attempts = 2;
    note(g, second, {.turn = true});
    REQUIRE(app::stored_runs(g.session).front().file.last().attempts == 2);
    CHECK(app::save_of_run(g.session, app::stored_runs(g.session).front().file).empty());
    REQUIRE(app::end_turn(g.session).empty());  // the first try, loaded and played on
    REQUIRE(app::write_auto_save(g.session).empty());
    const app::StoredRun run = app::stored_runs(g.session).front();
    CHECK(run.file.last().attempts == 1);
    CHECK(app::save_of_run(g.session, run.file).filename() == "SAVE10.omsave");
}

TEST_CASE("campaign runs: the run played last goes on, not the one whose file changed last (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-last");
    REQUIRE(app::end_turn(g.session).empty());  // run A stands at its first map
    const std::uint32_t a = g.session.campaign->run.seed;
    move_time(run_of_seed(g, a).path, std::chrono::hours{-3});
    note(g, at_ending(g, a + 1));  // run B is begun
    move_time(run_of_seed(g, a + 1).path, std::chrono::hours{-1});
    REQUIRE(app::stored_runs(g.session).front().file.last().seed == a + 1);
    app::forget_way(g.session);
    g.session.own_files = std::make_shared<app::OwnFiles>();  // A is loaded again
    put_campaign(g.session, patient());                       // as it was, without its end in two turns
    g.session.campaign = [&] {
        auto same = std::make_shared<app::CampaignGame>(*g.session.campaign);
        same->run.sha256 = run_of_seed(g, a).file.last().sha256;
        return same;
    }();
    app::note_played_turn(g.session);
    CHECK(app::stored_runs(g.session).front().file.last().seed == a);
    // Once for each game loaded: the turns after it write nothing.
    const auto time = fs::last_write_time(run_of_seed(g, a).path);
    app::note_played_turn(g.session);
    CHECK(fs::last_write_time(run_of_seed(g, a).path) == time);
}

TEST_CASE("campaign runs: an old ending that is only read again ends no run that goes on (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-old-ending");
    note(g, at_ending(g, 1));
    note(g, at_second(g, 1));                 // the last map is played once more
    note(g, at_ending(g, 1), {.go = false});  // and its old end is read
    app::note_finished(g.session, at_ending(g, 1));
    CHECK(app::can_go_on(run_of_seed(g, 1)));
    CHECK(run_of_seed(g, 1).file.last().station == "second");
    note(g, at_ending(g, 1));
    app::note_finished(g.session, at_ending(g, 1));
    CHECK_FALSE(app::can_go_on(run_of_seed(g, 1)));
}

TEST_CASE("campaign runs: a map with turns and without a save is no going on beside another save (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-no-save");
    note(g, at_second(g, 1), {.begins = true});
    REQUIRE(app::run_to_continue(g.session, slot_step(g)).has_value());  // it has only begun: nothing is lost
    note(g, at_second(g, 1), {.turn = true});
    CHECK(run_of_seed(g, 1).file.played);
    CHECK_FALSE(app::run_to_continue(g.session, slot_step(g)).has_value());
    CHECK(app::run_to_continue(g.session, {}).has_value());
    note(g, at_second(g, 1), {.begins = true});
    CHECK_FALSE(run_of_seed(g, 1).file.played);
}

TEST_CASE("campaign runs: a full disk takes no old run for a new one (#2103)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-full-many");
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        note(g, at_ending(g, seed));
    }
    {
        const DiskFullAfter disk(100);
        note(g, at_ending(g, 21));
    }
    CHECK(app::stored_runs(g.session).size() == 20);
    note(g, at_ending(g, 21));
    CHECK(app::stored_runs(g.session).size() == 20);
    (void)run_of_seed(g, 21);
}

TEST_CASE("campaign runs: a new number is one that every reader takes and no file has (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-number");
    campaign::Run run = at_ending(g, 1);
    note(g, run);
    CHECK(app::free_number(g.session, run) == 1);
    run.again = 2147483647;  // a file of somebody else's
    note(g, run);
    run.again = 1;
    note(g, run);
    const fs::path first = run_of_seed(g, 1).path;
    std::ofstream(first, std::ios::binary | std::ios::trunc) << "of a newer program";
    run.again = 0;
    const std::uint32_t next = app::free_number(g.session, run);
    CHECK(next == 2);
    run.again = next;
    CHECK(campaign::parse_run(campaign::run_lines(run)).has_value());
}

TEST_CASE("campaign runs: a run this program cannot play does not stand in the way of a save (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-wall");
    note(g, at_ending(g, 1));
    REQUIRE(app::run_to_continue(g.session, slot_step(g)).has_value());
    app::StoredRun run = run_of_seed(g, 1);
    run.file.files = {1, 2, 3};
    const std::vector<std::uint8_t> bytes = campaign::write_run_file(run.file);
    REQUIRE_FALSE(replace_file(run.path, bytes).has_value());
    CHECK_FALSE(app::run_to_continue(g.session, slot_step(g)).has_value());
}

TEST_CASE("campaign runs: his answers come back from the settings file, with those about other games (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-settings");
    const fs::path settings = g.session.save_dir / "openmoo2.ini";
    const std::string other = "0123456789abcdef:133795812000000000-35000";  // a NO about an ordinary game
    for (const std::uint32_t seed : {1U, 2U}) {
        note(g, at_ending(g, seed));
        move_time(run_of_seed(g, seed).path, kYear);
    }
    const auto restart = [&] {
        test::write_answers(settings, g.session.options.declined_states);
        g.session.options.declined_states = test::read_answers(settings);
        CHECK(g.session.options.declined_states.find(other) != std::string::npos);
    };
    // A NO to the first one, a YES to the second.
    g.session.options.declined_states = other;
    const app::StoredRun no = app::stored_runs(g.session).front(), yes = app::stored_runs(g.session).back();
    app::ContinueStep step = slot_step(g);
    REQUIRE(app::run_to_continue(g.session, step).value_or(app::RunToContinue{}).ask);
    step.answers = app::no_to_run(no);
    app::yes_to_run(g.session, yes, step);
    restart();
    const auto found = app::run_to_continue(g.session, slot_step(g));
    REQUIRE(found.has_value());
    CHECK(found->run.path == yes.path);
    CHECK_FALSE(found->ask);
    // The same when playing has settled it.
    g.session.options.declined_states = other;
    note(g, at_ending(g, 3), {.turn = true});
    CHECK(g.session.options.declined_states != other);
    restart();
    CHECK(app::stored_runs(g.session).front().file.last().seed == 3);
}

TEST_CASE("campaign runs: ten further runs do not push out a NO to a game (#2305)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-places");
    const std::string no = "0123456789abcdef:133795812000000000-35000";
    note(g, at_ending(g, 1));
    move_time(run_of_seed(g, 1).path, kYear);  // the run of a wrong clock, not played any more
    g.session.options.declined_states = app::with_declined({}, no);
    for (std::uint32_t seed = 2; seed <= 12; ++seed) {
        note(g, at_ending(g, seed), {.turn = true});
    }
    const fs::path settings = g.session.save_dir / "openmoo2.ini";
    test::write_answers(settings, g.session.options.declined_states);
    CHECK(test::read_answers(settings).find(no) != std::string::npos);
}

TEST_CASE("campaign runs: a run he plays now stands before one of a wrong clock (#2103)", "[app][campaign][runs]") {
    for (const std::chrono::hours by : {kYear, -26 * kYear}) {
        CAPTURE(by.count());
        Game g = with_slot("campaign-run-since");
        note(g, at_ending(g, 1));
        move_time(run_of_seed(g, 1).path, by);
        note(g, at_ending(g, 2));  // no turn yet, and not over the main menu
        CHECK(app::stored_runs(g.session).front().file.last().seed == 1);
        note(g, at_ending(g, 2), {.turn = true});
        CHECK(app::stored_runs(g.session).front().file.last().seed == 2);
        // The other one is played again: it is the last one now.
        note(g, at_ending(g, 1), {.turn = true});
        CHECK(app::stored_runs(g.session).front().file.last().seed == 1);
    }
}

TEST_CASE("campaign runs: a run he plays now stays before one whose wrong time has passed (#2103)",
          "[app][campaign][runs]") {
    // The clock was three hours ahead, then it was set right; now that time is over, and no file looks wrong any more.
    Game g = with_slot("campaign-run-passed");
    note(g, at_ending(g, 1));
    move_time(run_of_seed(g, 1).path, std::chrono::hours{3});
    note(g, at_ending(g, 2), {.turn = true});
    move_time(run_of_seed(g, 1).path, std::chrono::hours{-4});
    // The mark is about the time the file has, and here time cannot pass: say it again for the time of now.
    app::yes_to_run(g.session, run_of_seed(g, 2), {});
    move_time(run_of_seed(g, 2).path, std::chrono::hours{-2});
    move_time(g.session.save_dir / "SAVE10.omsave", std::chrono::hours{-5});
    CHECK(app::stored_runs(g.session).front().file.last().seed == 2);
    const auto found = app::run_to_continue(g.session, slot_step(g));
    REQUIRE(found.has_value());
    CHECK(found->run.file.last().seed == 2);
    CHECK_FALSE(found->ask);
}

TEST_CASE("campaign runs: a clock wrong by hours does not hide the save that is further (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-hours");
    put_campaign(g.session, patient());
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::save_to_slot(g.session, 3, "mine").empty());
    REQUIRE(app::end_turn(g.session).empty());
    REQUIRE(app::write_auto_save(g.session).empty());
    move_time(g.session.save_dir / "SAVE10.omsave", std::chrono::hours{-2});  // the clock had fallen back
    const auto saves = app::saves_of_run(g.session, app::stored_runs(g.session).front().file);
    REQUIRE(saves.size() == 1);
    CHECK(saves.front().stardate == g.session.save->header.stardate_x10);
}

TEST_CASE("campaign runs: the date of a save is whole after a very long map (#2103)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-long");
    auto late = std::make_shared<save::SaveFile>(*g.session.save);
    constexpr std::uint32_t kLate = 70000;  // more than the 16 bits of the header hold
    save::set_full_stardate(*late, kLate);
    g.session.save = late;
    REQUIRE(app::save_to_slot(g.session, 3, "late").empty());
    note(g, g.session.campaign->run, {.turn = true});
    const auto saves = app::saves_of_run(g.session, app::stored_runs(g.session).front().file);
    REQUIRE_FALSE(saves.empty());
    CHECK(saves.front().stardate == kLate);
}

TEST_CASE("campaign runs: after a wrong clock the save that is further on the same way counts (#2103)",
          "[app][campaign][runs]") {
    for (const std::chrono::hours by : {kYear, -26 * kYear}) {
        for (const bool program_was_wrong : {true, false}) {
            CAPTURE(by.count(), program_was_wrong);
            Game g = with_slot("campaign-run-saves");
            put_campaign(g.session, patient());
            REQUIRE(app::end_turn(g.session).empty());
            REQUIRE(app::save_to_slot(g.session, 3, "mine").empty());
            REQUIRE(app::end_turn(g.session).empty());
            REQUIRE(app::write_auto_save(g.session).empty());
            move_time(g.session.save_dir / (program_was_wrong ? "SAVE10.omsave" : "SAVE3.omsave"), by);
            const app::StoredRun run = app::stored_runs(g.session).front();
            const auto saves = app::saves_of_run(g.session, run.file);
            REQUIRE(saves.size() == 1);
            CHECK(saves.front().stardate == g.session.save->header.stardate_x10);  // or a kept copy of this state
        }
    }
}

TEST_CASE("campaign runs: played on from a save of his own, with another game in slot 10 (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-own-save");
    // Slot 3 has a map of a run that began anew; slot 10 is of another run.
    auto second = std::make_shared<app::CampaignGame>(*g.session.campaign);
    second->run = at_second(g, 7);
    g.session.campaign = second;
    REQUIRE(app::save_to_slot(g.session, 3, "mine").empty());
    move_time(g.session.save_dir / "SAVE3.omsave", std::chrono::hours{-3});
    move_time(g.session.save_dir / "SAVE10.omsave", std::chrono::hours{-2});
    note(g, second->run, {.turn = true});
    const auto found = app::run_to_continue(g.session, slot_step(g));
    REQUIRE(found.has_value());
    CHECK_FALSE(found->ask);
    CHECK(app::save_of_run(g.session, found->run.file).filename() == "SAVE3.omsave");
    // With this run in slot 10 the save goes on as ever.
    REQUIRE(app::write_auto_save(g.session).empty());
    move_time(g.session.save_dir / "SAVE10.omsave", std::chrono::hours{-1});
    CHECK_FALSE(app::run_to_continue(g.session, slot_step(g)).has_value());
}

TEST_CASE("campaign runs: a run he has left for another one is not asked about (#2103)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-left");
    note(g, at_ending(g, 1));
    move_time(run_of_seed(g, 1).path, -26 * kYear);  // an empty battery
    // Since then he plays another run, whose map is in slot 10; the clock was wrong once more.
    auto second = std::make_shared<app::CampaignGame>(*g.session.campaign);
    second->run = at_second(g, 7);
    g.session.campaign = second;
    REQUIRE(app::write_auto_save(g.session).empty());
    note(g, second->run, {.turn = true});
    move_time(run_of_seed(g, 7).path, kYear);
    CHECK_FALSE(app::run_to_continue(g.session, slot_step(g)).has_value());
}

TEST_CASE("campaign runs: a run that is passed over hides no older one (#2103)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-hidden");
    note(g, at_ending(g, 1));
    move_time(run_of_seed(g, 1).path, std::chrono::hours{-1});
    move_time(g.session.save_dir / "SAVE10.omsave", std::chrono::hours{-2});
    const auto continues = [&] {
        const auto found = app::run_to_continue(g.session, slot_step(g));
        REQUIRE(found.has_value());
        CHECK_FALSE(found->ask);
        return found->run.file.last().seed;
    };
    note(g, at_ending(g, 2));
    CHECK(continues() == 2);
    app::StoredRun strange = run_of_seed(g, 2);
    strange.file.files = {1, 2, 3};  // no campaign this program can open
    REQUIRE_FALSE(replace_file(strange.path, campaign::write_run_file(strange.file)).has_value());
    CHECK(continues() == 1);
    note(g, at_second(g, 3), {.turn = true});  // a played map without its save
    CHECK(continues() == 1);
}

TEST_CASE("campaign runs: an ending read in one program ends no run that stands elsewhere in another (#2103)",
          "[app][campaign][runs]") {
    Game a = with_slot("campaign-run-other-program");
    Game b = with_slot("campaign-run-other-program-b");
    b.session.save_dir = a.session.save_dir;
    note(a, at_ending(a, 1));
    note(b, at_second(a, 1), {.turn = true});
    app::note_finished(a.session, at_ending(a, 1));
    CHECK(run_of_seed(a, 1).file.last().station == "second");
    CHECK(app::can_go_on(run_of_seed(a, 1)));
}

TEST_CASE("campaign runs: a save and a run of the same time: the further one goes on (#2103)",
          "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-same-time");
    const std::uint32_t seed = g.session.campaign->run.seed;
    note(g, at_ending(g, seed));
    fs::last_write_time(run_of_seed(g, seed).path, fs::last_write_time(g.session.save_dir / "SAVE10.omsave"));
    const auto found = app::run_to_continue(g.session, slot_step(g));
    REQUIRE(found.has_value());
    CHECK_FALSE(found->ask);
    // A save of another way or of another game is no state behind this run.
    note(g, at_ending(g, seed + 1));
    fs::remove(run_of_seed(g, seed).path);
    fs::last_write_time(run_of_seed(g, seed + 1).path, fs::last_write_time(g.session.save_dir / "SAVE10.omsave"));
    CHECK_FALSE(app::run_to_continue(g.session, slot_step(g)).has_value());
}

TEST_CASE("campaign runs: a number of which only a save is left is not given again (#2103)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-number-save");
    const campaign::Run run = g.session.campaign->run;
    CHECK(app::free_number(g.session, run) == 1);  // slot 10 is of this very run
    auto fifth = std::make_shared<app::CampaignGame>(*g.session.campaign);
    fifth->run.again = 5;
    g.session.campaign = fifth;
    REQUIRE(app::save_to_slot(g.session, 3, "fifth").empty());
    CHECK(app::free_number(g.session, run) == 6);
    campaign::Run other = run;
    other.seed += 1;
    CHECK(app::free_number(g.session, other) == 0);
}

TEST_CASE("campaign runs: no file is written that nobody could read (#2103)", "[app][campaign][runs]") {
    Game g = with_slot("campaign-run-large");
    note(g, at_second(g, 1));
    app::StoredRun run = run_of_seed(g, 1);
    const std::size_t small = campaign::write_run_file(run.file).size();
    run.file.unknown.push_back({{'x', 't', 'r', 'a'}, std::vector<std::uint8_t>(campaign::kMaxRunFile - small - 50)});
    REQUIRE_FALSE(replace_file(run.path, campaign::write_run_file(run.file)).has_value());
    REQUIRE(run_of_seed(g, 1).file.last().station == "second");
    app::forget_way(g.session);
    note(g, at_ending(g, 1));  // a station more does not fit: the oldest one goes, and where he stands is written
    CHECK(app::run_is_kept(g.session, at_ending(g, 1)));
    CHECK(run_of_seed(g, 1).file.last().station == "good");
    CHECK(run_of_seed(g, 1).file.entrances.size() < run.file.entrances.size() + 1);

    // Not even this one station fits: the file of before stays.
    run.file.unknown.clear();
    run.file.entrances = {run.file.entrances.at(run.file.current)};
    run.file.current = 0;
    constexpr std::size_t kHeadOfPart = 8;
    run.file.unknown.push_back(
        {{'x', 't', 'r', 'a'},
         std::vector<std::uint8_t>(campaign::kMaxRunFile - kHeadOfPart - campaign::write_run_file(run.file).size())});
    const auto full = campaign::write_run_file(run.file);
    REQUIRE(full.size() == campaign::kMaxRunFile);
    REQUIRE_FALSE(replace_file(run.path, full).has_value());
    app::forget_way(g.session);
    note(g, at_ending(g, 1));
    CHECK_FALSE(app::run_is_kept(g.session, at_ending(g, 1)));
    CHECK(run_of_seed(g, 1).file.last().station == "second");
}

namespace {

// What a thread has on macOS when nobody says a size; the main thread of Windows has twice as much.
constexpr std::size_t kSmallStack = std::size_t{512} * 1024;

// Sequences "s0", "s1" ... of which nobody reads a word, each leading to the next one, the last one to `end`.
std::string silent(std::size_t count, const std::string& end) {
    std::string out;
    for (std::size_t n = 0; n < count; ++n) {
        out += R"({ "id": "s)" + std::to_string(n) + R"(", "kind": "sequence", "title": "first.title",
"steps": [{ "show": "text", "when": { "is": "flag", "variable": "met" }, "text": "title" }], "links": [{ "to": ")" +
               (n + 1 < count ? "s" + std::to_string(n + 1) : end) + "\" }] },\n";
    }
    return out;
}

std::shared_ptr<const campaign::Package> opened(const std::string& json) {
    const auto package = campaign::open_package(test::small_files(json));
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}

// The small campaign with a scene before its briefing that asks, and a page only for who has met somebody.
std::string asks_first() {
    std::string json = test::with(patient(), "\"nodes\": [", R"("scenes": [
{ "id": "first_word", "talk": [{ "text": "hello" }], "answers": [{ "id": "yes", "text": "title" }] }],
"nodes": [)");
    return test::with(json, "\"goals\": [", R"("briefing": { "scene": "first_word", "pages": [{ "text": "hello" },
{ "when": { "is": "flag", "variable": "met" }, "text": "title" }] },
"goals": [)");
}

}  // namespace

TEST_CASE("campaign game: 196 stations without a word are passed on a small stack (#2354)", "[app][campaign]") {
    Game g = running_game("campaign-silent", save::SidecarMode::modern);
    std::string json = test::with(patient(), "\"start\": \"first\"", "\"start\": \"s0\"");
    json = test::with(json, "{ \"id\": \"good\"", silent(196, "good") + "{ \"id\": \"good\"");
    const auto package = opened(json);
    const campaign::Run run = campaign::start_run(*package, campaign::Level::normal, 5);
    CHECK(campaign::check_run(*package, run).empty());
    const std::string why =
        run_on_stack(kSmallStack, [&] { (void)app::enter_campaign_station(g.options, g.session, package, run, {}); });
    CHECK(why.empty());
    REQUIRE(g.session.campaign_way);
    CHECK(g.session.campaign_way->file.last().station == "good");
}

// What the player reads of the circle is in campaign_runs_data_test.cpp: a box needs the pictures of the game.
TEST_CASE("campaign game: a story that goes round without a word ends, and no such run goes on (#2354)",
          "[app][campaign]") {
    Game g = running_game("campaign-ring", save::SidecarMode::modern);
    const auto package = opened(test::with(patient(), "{ \"id\": \"good\"", silent(2, "s0") + "{ \"id\": \"good\""));
    campaign::Run run = campaign::start_run(*package, campaign::Level::normal, 5);
    campaign::RunFile file{.entrances = {{.run = run}}, .files = campaign::pack_files(package->files)};
    CHECK(app::campaign_of_run(file).has_value());
    file.entrances.push_back({.run = run});
    file.entrances.back().run.station = "s1";
    const auto refused = app::campaign_of_run(file);  // he stands elsewhere, but could begin again from there
    REQUIRE_FALSE(refused.has_value());
    CHECK(contains(refused.error(), "no way of the campaign leads to the station s1"));
    // Past the checks, for the guard of enter_station().
    run.station = "s0";
    const std::string why =
        run_on_stack(kSmallStack, [&] { (void)app::enter_campaign_station(g.options, g.session, package, run, {}); });
    CHECK(why.empty());
}

TEST_CASE("campaign game: 200 scenes in which nobody says a word are passed on a small stack (#2354)",
          "[app][campaign]") {
    Game g = running_game("campaign-silent-scenes", save::SidecarMode::modern);
    std::string scenes;
    for (std::size_t n = 0; n < campaign::kMaxScenes; ++n) {
        scenes += (n == 0 ? "" : ",\n") + std::string{R"({ "id": "s)"} + std::to_string(n) +
                  R"(", "talk": [{ "when": { "is": "flag", "variable": "met" }, "text": "title" }] })";
    }
    put_campaign(g.session, test::with(patient(), "\"nodes\": [", "\"scenes\": [" + scenes + "],\n\"nodes\": ["));
    auto waiting = std::make_shared<app::CampaignGame>(*g.session.campaign);
    for (std::size_t n = 0; n < campaign::kMaxScenes; ++n) {
        waiting->state.scenes.push_back({.scene = static_cast<int>(n), .turn = 1});
    }
    g.session.campaign = std::move(waiting);
    int went_on = 0;
    const std::string why = run_on_stack(kSmallStack, [&] {
        (void)app::show_waiting_scenes(g.session, [&went_on] {
            ++went_on;
            return ui::Transition::stay();
        });
    });
    CHECK(why.empty());
    CHECK(went_on == 1);
    CHECK(g.session.campaign->state.scenes.empty());
}

TEST_CASE("campaign game: the goals window shows the pages that were read at the start (#2365)",
          "[app][campaign][saves]") {
    Game g = running_game("campaign-same-pages", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, asks_first());
    const auto change = [&](const auto& what) {
        auto game = std::make_shared<app::CampaignGame>(*g.session.campaign);
        what(*game);
        g.session.campaign = game;
    };
    REQUIRE(app::answer_campaign(g.session, 0, 0).empty());
    change([](app::CampaignGame& now) { sim::scene_heard(now.mission, now.state); });
    CHECK(app::briefing_boxes(g.session, *g.session.campaign).size() == 2);  // one page, the goals
    change([](app::CampaignGame& now) { now.state.variables[0] = 1; });      // an event of the map
    CHECK(app::goal_boxes(g.session, *g.session.campaign).size() == 2);
    REQUIRE(app::save_to_slot(g.session, 3, "pages").empty());
    const sim::MissionState saved = g.session.campaign->state;
    const auto map =
        app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE3"));
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(g.session.campaign);
    CHECK(g.session.campaign->state == saved);
    CHECK(app::goal_boxes(g.session, *g.session.campaign).size() == 2);
    // The map's own part has no line for it: an older program would refuse the whole save.
    save::Sidecar parts = app::make_sidecar(g.session);
    REQUIRE(parts.campaign_briefing.size() == 3);
    CHECK(parts.campaign_more.back() == "opening");
    CHECK(std::ranges::none_of(parts.campaign_map, [](const std::string& l) { return contains(l, "brief"); }));
    // Values that do not fit, or are of another map, are left out, and the save is loaded.
    for (const std::vector<std::string>& other :
         std::vector<std::vector<std::string>>{{parts.campaign_briefing[0], "value 7", "value 5"},
                                               {parts.campaign_briefing[0], "value 0"},
                                               {"map elsewhere 1 0", "value 0", "value 5"},
                                               {}}) {
        parts.campaign_briefing = other;
        const fs::path file = g.root / "other.omsave";
        REQUIRE(save::write_remake_game(file, *g.session.save, parts, save::kOriginNewGame, "").empty());
        const auto read = app::load_into_session(g.options, g.session, file);
        INFO((read ? std::string{} : read.error()));
        REQUIRE(read.has_value());
        CHECK(g.session.campaign->state.briefed == g.session.campaign->state.variables);
        parts = app::make_sidecar(g.session);
    }
}

TEST_CASE("campaign game: UNDO after an answer does not speak of another empire (#2368)", "[app][campaign][undo]") {
    Game g = running_game("campaign-undo-answer", save::SidecarMode::modern);
    put_campaign(g.session, asks_first());
    REQUIRE(app::answer_campaign(g.session, 0, 0).empty());
    CHECK(app::undo_end_text(g.session.undo.end(), false).find("empire") == std::string_view::npos);
    CHECK(app::undo_end_text(g.session.undo.end(), true).find("Reich") == std::string_view::npos);
    CHECK(g.session.undo.end() == app::UndoEnd::said);
}

TEST_CASE("campaign game: a message in which nobody speaks has the title of the campaign before it (#2534)",
          "[app][campaign]") {
    Game g = running_game("campaign-nobody-speaks", save::SidecarMode::modern);
    put_campaign(g.session, patient());
    using Kind = sim::MissionNews::Kind;
    for (const Language language : {Language::english, Language::german}) {
        g.session.language = language;
        const std::string before = language == Language::german ? "Kampagne \"" : "Campaign \"";
        const auto told = [&](sim::MissionNews news) {
            news.kind = Kind::message;
            news.text = "hello";
            const auto reports = app::news_reports(g.session, *g.session.campaign, {news});
            REQUIRE(reports.size() == 1);
            return reports[0];
        };
        const std::string alone = told({}), by_rival = told({.who = 1}), by_script = told({.who = 1, .script = true});
        INFO(alone << "\n" << by_rival << "\n" << by_script);
        CHECK(alone.starts_with(before + "Small\": "));
        CHECK(by_script == alone);
        CHECK_FALSE(by_rival.starts_with(before));
        CHECK(by_rival.ends_with(alone.substr(alone.find("\": ") + 3)));
        // Those at the start of the map know who speaks for their further pages, too (#2879).
        app::CampaignGame game = *g.session.campaign;
        game.opening = {{.kind = Kind::message, .text = "hello", .script = true}};
        const app::CampaignBox box = app::briefing_boxes(g.session, game).back();
        CHECK(box.head == before + "Small\"");
        CHECK(box.text == alone);
    }
}

TEST_CASE("campaign game: who may stay on a won map reads what else the turn brought (#2364)", "[app][campaign]") {
    Game g = running_game("campaign-other-goals", save::SidecarMode::modern);
    put_campaign(g.session, patient());
    using Kind = sim::MissionNews::Kind;
    const std::vector<sim::MissionNews> news{{.kind = Kind::goal_reached, .index = 0},
                                             {.kind = Kind::goal_reached, .index = 1},
                                             {.kind = Kind::goal_failed, .index = 1},
                                             {.kind = Kind::failure, .index = 0}};
    app::CampaignGame game = *g.session.campaign;
    CHECK(app::news_reports(g.session, game, news).size() == 3);  // in the middle of the map
    game.state.result = "won";
    CHECK(app::news_reports(g.session, game, news).empty());  // the result names them
    game.state.play_on = sim::PlayOn::offered;
    const std::vector<std::string> told = app::news_reports(g.session, game, news);
    REQUIRE(told.size() == 2);  // the victory itself is what the question says
    CHECK(told[0].starts_with("Goal reached: "));
    CHECK(contains(told[0], "500"));
    CHECK(told[1].starts_with("Goal missed: "));
    // An answer behind the victory closes the last goal: nobody is asked, and the result names it.
    game.state.goals[1].state = sim::GoalState::reached;
    CHECK(app::news_reports(g.session, game, news).empty());
}

TEST_CASE("campaign runs: after a second restart the story still knows the names of the map (#2361)",
          "[app][campaign][runs]") {
    Game g = running_game("campaign-run-names", save::SidecarMode::modern);
    std::string json = test::with(patient(), "\"to\": \"good\"", "\"to\": \"tale\"");
    json = test::with(json, "{ \"id\": \"good\"", R"({ "id": "tale", "kind": "sequence", "title": "hello",
"steps": [{ "show": "text", "text": "hello" }], "links": [{ "to": "fork" }] },
{ "id": "fork", "kind": "choice", "title": "hello", "options": [{ "id": "on", "text": "hello", "to": "second" },
{ "id": "home", "text": "title", "to": "good" }] },
{ "id": "second", "kind": "map", "title": "first.title", "galaxy": { "source": "generated", "seed": 7, "size": 0 },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }],
"places": [{ "id": "gate", "star": 1 }],
"goals": [{ "id": "go", "need": "required", "points": 1, "when": { "is": "turn_reached", "turn": 5 } }],
"links": [{ "on": "won", "to": "good" }] },
{ "id": "good")");
    put_campaign(g.session, json);
    const std::shared_ptr<const campaign::Package> package = g.session.campaign->package;
    const std::string gate = g.session.save->stars.at(3).name;
    REQUIRE_FALSE(gate.empty());
    const app::CampaignSeat seat{.ruler = "R"};
    campaign::Run run = g.session.campaign->run;
    run.results.push_back({.station = "first", .result = "won", .turns = 3});
    run.station = "tale";
    app::note_station(g.session, *package, run, seat, {.behind = app::names_of_map(g.session, run)});
    // Another program goes on from the file: no map is open there.
    const auto stored = [&] {
        const auto runs = app::stored_runs(g.session);
        REQUIRE(runs.size() == 1);
        return runs.front().file;
    };
    g.session.campaign.reset();
    g.session.campaign_way = std::make_shared<const app::CampaignWay>(app::CampaignWay{stored(), true});
    run.station = "fork";
    app::note_station(g.session, *package, run, seat, {.behind = app::names_of_map(g.session, run)});
    campaign::RunFile file = stored();
    REQUIRE(file.last().station == "fork");
    CHECK_FALSE(file.entrances.at(file.current).behind.empty());
    const std::string words = app::station_words(g.session, *package, file, file.current);
    INFO(words);
    CHECK(contains(words, " at " + gate + "."));
    // The choice is told with the names of the map before it, also behind the next one.
    run = campaign::after_fork(package->campaign, run, 0);
    REQUIRE(run.station == "second");
    file.current = campaign::take_entrance(file, {.run = run});
    CHECK(contains(app::history_words(g.session, *package, file, file.current), " at " + gate + "."));
    run.results.push_back({.station = "second", .result = "won", .turns = 5});
    run.station = "good";
    file.current = campaign::take_entrance(
        file, {.run = run, .behind = {.empires = {{.ruler = "R"}}, .stars = {{.number = 1, .name = "Elsewhere"}}}});
    const std::string history = app::history_words(g.session, *package, file, file.current);
    INFO(history);
    CHECK(contains(history, " at " + gate + "."));
}

TEST_CASE("campaign runs: the history tells the last maps, however many a file has (#2361)", "[app][campaign][runs]") {
    Game g = running_game("campaign-run-history", save::SidecarMode::modern);
    put_campaign(g.session, two_maps());
    campaign::Run run = g.session.campaign->run;
    for (int n = 1; n <= 300; ++n) {
        run.results.push_back({.station = "first", .result = "won", .turns = n});
    }
    const campaign::RunFile file{.ruler = "R", .entrances = {{.run = run}}};
    const std::string history = app::history_words(g.session, *g.session.campaign->package, file, 0);
    CHECK(std::ranges::count(history, '\n') == 19);
    CHECK(contains(history, " 300 turns"));
    CHECK_FALSE(contains(history, " 280 turns"));
}

TEST_CASE("campaign runs: Go on takes the newest run that can be opened (#2429)", "[app][campaign][runs]") {
    Game g = running_game("campaign-run-open", save::SidecarMode::modern);
    put_campaign(g.session, two_maps());
    app::StoredRun good;
    good.file.entrances = {{.run = g.session.campaign->run}};
    good.file.files = campaign::pack_files(g.session.campaign->package->files);
    app::StoredRun refused = good, over = good;
    refused.file.files = {1, 2, 3};
    over.file.finished = true;
    const std::vector<app::StoredRun> runs{over, refused, good, good};
    CHECK(app::run_to_go_on(runs) == &runs[2]);
    const std::vector<app::StoredRun> none{over, refused, refused};
    CHECK(app::run_to_go_on(none) == &none[1]);  // Go on says why
    CHECK(app::run_to_go_on({over}) == nullptr);
    CHECK(app::run_to_go_on({}) == nullptr);
}

TEST_CASE("campaign runs: the ruler stands before a run only when there are several (#2367)", "[app][campaign][runs]") {
    app::Session session;
    std::vector<app::StoredRun> runs(2);
    runs[0].file.ruler = runs[1].file.ruler = "Ada";
    CHECK(app::ruler_before(session, runs, runs[0].file).empty());
    runs[1].file.ruler = "Bo";
    CHECK(app::ruler_before(session, runs, runs[0].file) == "Ada, ");
    CHECK(app::ruler_before(session, runs, runs[1].file) == "Bo, ");
}

TEST_CASE("campaign game: the author decides whether the player is asked to stay on a won map (#2444)",
          "[app][campaign][saves]") {
    // The map is won after two turns, and the goal of 500 coins is still open.
    const std::string forbids =
        test::with(two_maps(), "\"start\": \"first\",", "\"start\": \"first\", \"play_on\": false,");
    for (const bool allowed : {true, false}) {
        CAPTURE(allowed);
        Game g = running_game("campaign-may-stay", save::SidecarMode::modern);
        set_money(g.session, 100);
        put_campaign(g.session, allowed ? two_maps() : forbids);
        g.session.in_game = true;
        REQUIRE(app::end_turn(g.session).empty());
        REQUIRE(app::end_turn(g.session).empty());
        REQUIRE(app::campaign_map_ended(g.session));
        const auto asked = [&] {
            const app::CampaignGame& game = *g.session.campaign;
            REQUIRE(sim::optional_goal_open(game.mission, game.state));
            return sim::asks_to_play_on(game.mission, game.state);
        };
        CHECK(asked() == allowed);
        // The same after a restart: the save has the files of its campaign.
        REQUIRE(app::save_to_slot(g.session, 3, "won").empty());
        const auto map =
            app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE3"));
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        REQUIRE(g.session.campaign);
        CHECK(asked() == allowed);
    }
}

// ---- the goals beside the map and their window (#2927) ----

namespace {

std::string words_of(const ui::ModPage& page) {
    std::string out = page.whose + "|" + page.when + "\n";
    for (const ui::ModPagePart& p : page.parts) {
        out += p.text + (p.value ? std::format(" {}", *p.value) : std::string{}) +
               (p.state.empty() ? "" : " [" + p.state + "]") + "\n";
    }
    return out;
}

}  // namespace

TEST_CASE("campaign goals: the strip has what is open, the window everything (#2927)", "[app][campaign][goals]") {
    Game g = running_game("campaign-goals-page", save::SidecarMode::modern);
    std::string json = test::with(patient(), "\"start\": 5 }", "\"start\": 5, \"show\": \"hello\", \"bar\": true }");
    json = test::with(json, "{ \"id\": \"rich\"",
                      R"({ "id": "secret", "need": "optional", "hidden": true, "text": "bad.title",)"
                      R"( "when": { "is": "turn_reached", "turn": 90 } }, { "id": "rich")");
    put_campaign(g.session, json);
    const auto beside = [&] { return words_of(app::goals_beside(g.session, *g.session.campaign)); };
    const auto window = [&] { return words_of(app::goals_page(g.session, *g.session.campaign)); };
    for (const auto& text : {beside(), window()}) {
        INFO(text);
        CHECK(contains(text, "First|"));
        CHECK(contains(text, "To win:\n"));
        CHECK(contains(text, "If you can:\n"));
        CHECK(contains(text, " of 3]"));
        CHECK(contains(text, " 5\n"));          // the counter
        CHECK_FALSE(contains(text, "Bad"));     // hidden
        CHECK_FALSE(contains(text, "met"));     // no flag, no id
        CHECK_FALSE(contains(text, "{place"));  // the names are filled in
    }
    CHECK_FALSE(contains(beside(), "The map is lost when:"));
    CHECK(contains(window(), "The map is lost when:"));
    CHECK(contains(window(), "|Turn 1\n"));
    // One goal is reached, the other one missed.
    const auto with_states = [&](sim::GoalState hold, sim::GoalState rich) {
        auto game = std::make_shared<app::CampaignGame>(*g.session.campaign);
        game->state.goals[0].state = hold;
        game->state.goals[2].state = rich;
        game->state.variables[1] = 9;
        g.session.campaign = game;
    };
    with_states(sim::GoalState::open, sim::GoalState::reached);
    CHECK(contains(beside(), "To win:"));
    CHECK_FALSE(contains(beside(), "If you can:"));
    CHECK(contains(beside(), " 9\n"));
    CHECK(contains(window(), "[reached]"));
    with_states(sim::GoalState::failed, sim::GoalState::reached);
    CHECK(contains(beside(), "No goal is open."));
    CHECK(contains(window(), "[missed]"));
    const ui::ModPage page = app::goals_page(g.session, *g.session.campaign);
    CHECK(std::ranges::count_if(page.parts, &ui::ModPagePart::pale) == 1);
}

TEST_CASE("campaign goals: what another empire has stands neither beside the map nor in the window (#2927)",
          "[app][campaign][goals]") {
    Game g = running_game("campaign-goals-strangers", save::SidecarMode::modern);
    put_campaign(g.session, test::with(patient(), "\"is\": \"treasury\", \"who\": \"player\"",
                                       "\"is\": \"treasury\", \"who\": \"rival\""));
    for (const auto& page :
         {app::goals_beside(g.session, *g.session.campaign), app::goals_page(g.session, *g.session.campaign)}) {
        const std::string text = words_of(page);
        INFO(text);
        CHECK(contains(text, "500"));
        CHECK_FALSE(contains(text, " of 500"));
        CHECK(contains(text, " of 3]"));
    }
}

TEST_CASE("campaign goals: three lines on where the player is (#2927)", "[app][campaign][goals]") {
    Game g = running_game("campaign-goals-recap", save::SidecarMode::modern);
    put_campaign(g.session, patient());
    const auto text = [&] { return app::recap_box(g.session, *g.session.campaign).text; };
    INFO(text());
    CHECK(text().starts_with("Campaign \"Small\", map 1: First\n\nTurn 1. 2 goals are open.\n\nTo win: "));
    CHECK(contains(text(), " of 3)"));
    auto game = std::make_shared<app::CampaignGame>(*g.session.campaign);
    game->state.goals[0].state = sim::GoalState::reached;
    g.session.campaign = game;
    CHECK(contains(text(), "Turn 1. One goal is open.\n\nIf you can: "));
    game = std::make_shared<app::CampaignGame>(*g.session.campaign);
    game->state.goals[1].state = sim::GoalState::failed;
    g.session.campaign = game;
    CHECK(text().ends_with("Turn 1. No goal is open."));
}

// The guide says itself what is to be done: the strip comes when it is over.
TEST_CASE("campaign goals: no strip and no lines after loading as long as a guide speaks (#2927)",
          "[app][campaign][goals]") {
    Game g = running_game("campaign-goals-guide", save::SidecarMode::modern);
    g.session.in_game = true;
    g.session.comforts = ComfortFeatures{};
    put_campaign(g.session, test::with(patient(), "\"goals\": [", R"("guide": { "steps": [
{ "id": "one", "pages": [{ "text": "hello" }], "way": [{ "on": "galaxy-map" }] },
{ "id": "two", "pages": [{ "text": "hello" }], "way": [{ "on": "galaxy-map" }] }] },
"goals": [)"));
    auto later = std::make_shared<save::SaveFile>(*g.session.save);
    later->header.stardate_x10 = 35004;
    g.session.save = later;
    for (const int step : {0, 1, 2}) {
        INFO("step " << step);
        auto at = std::make_shared<app::CampaignGame>(*g.session.campaign);
        at->guide_step = step;
        g.session.campaign = at;
        CHECK(app::goals_beside_map(g.session) == (step == 2));
        ui::GalaxyMapScreen map(sim::GalaxyView{}, ui::MapViewport::whole_galaxy(15, 1), nullptr);
        app::arm_recap(g.session, map);
        CHECK(map.has_start_prompt() == (step == 2));
    }
}

TEST_CASE("campaign goals: no strip without a campaign, in Classic or switched off (#2927)", "[app][campaign][goals]") {
    Game g = running_game("campaign-goals-when", save::SidecarMode::modern);
    g.session.in_game = true;
    g.session.comforts = ComfortFeatures{};
    CHECK_FALSE(app::goals_beside_map(g.session));
    put_campaign(g.session, patient());
    CHECK(app::goals_beside_map(g.session));
    g.session.comforts.campaign_goals = false;
    CHECK_FALSE(app::goals_beside_map(g.session));
    g.session.comforts.campaign_goals = true;
    g.session.program_mode = save::SidecarMode::classic;
    CHECK_FALSE(app::goals_beside_map(g.session));
    CHECK_FALSE(ComfortFeatures::none().campaign_goals);
    g.session.program_mode = save::SidecarMode::modern;
    g.session.in_game = false;
    CHECK_FALSE(app::goals_beside_map(g.session));
}

TEST_CASE("campaign goals: the game's own victories are what there is to do where the author asks for nothing (#2927)",
          "[app][campaign][goals]") {
    Game g = running_game("campaign-goals-usual", save::SidecarMode::modern);
    const std::string usual = test::with(patient(), "\"places\":", "\"usual_victory\": \"wins_map\", \"places\":");
    const auto beside = [&] { return words_of(app::goals_beside(g.session, *g.session.campaign)); };
    const auto recap = [&] { return app::recap_box(g.session, *g.session.campaign).text; };
    // Beside a goal of the author's that wins the map they are one key away.
    put_campaign(g.session, usual);
    CHECK_FALSE(contains(beside(), "council"));
    CHECK_FALSE(contains(recap(), "council"));
    // Without one they come first, and nobody counts them as goals.
    put_campaign(g.session, test::with(usual, "\"need\": \"required\"", "\"need\": \"optional\""));
    INFO(beside());
    INFO(recap());
    CHECK(contains(beside(), "The map is won when:\nAll other empires are destroyed\n"));
    CHECK(beside().find("The map is won when:") < beside().find("If you can:"));
    CHECK(contains(recap(), "Turn 1. 2 goals are open.\n\nThe map is won when: All other empires are destroyed; The "));
    auto game = std::make_shared<app::CampaignGame>(*g.session.campaign);
    for (sim::GoalProgress& goal : game->state.goals) {
        goal.state = sim::GoalState::reached;
    }
    g.session.campaign = game;
    CHECK_FALSE(contains(beside(), "No goal is open."));
    CHECK_FALSE(contains(beside(), "If you can:"));
    CHECK(contains(beside(), "The galactic council elects you"));
    CHECK(contains(recap(), "Turn 1.\n\nThe map is won when: "));
}

TEST_CASE("campaign goals: a text with line breaks keeps its words apart (#2927)", "[app][campaign][goals]") {
    Game g = running_game("campaign-goals-breaks", save::SidecarMode::modern);
    std::string json = test::with(patient(), "\"start\": 5 }", "\"start\": 5, \"show\": \"bad.title\" }");
    json = test::with(json, "{ \"id\": \"hold\",", "{ \"id\": \"hold\", \"text\": \"hello\",");
    put_campaign(g.session, json, campaign::FilesFrom::author,
                 R"({ "title": "Small", "first.title": "First", "good.title": "Good",)"
                 R"( "bad.title": "Lamps\nlit", "hello": "Hold the gate\nuntil turn 40" })");
    for (const auto& page :
         {app::goals_beside(g.session, *g.session.campaign), app::goals_page(g.session, *g.session.campaign)}) {
        const std::string text = words_of(page);
        INFO(text);
        CHECK(contains(text, "Hold the gate until turn 40"));
        CHECK(contains(text, "Lamps lit 5"));
    }
}

namespace {

// A screen with a name of the game's.
class Stands final : public ui::Screen {
public:
    explicit Stands(std::string name) : name_(std::move(name)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::string name_;
};

}  // namespace

TEST_CASE("campaign goals: while a turn asks something the strip stays with the words from before (#2927)",
          "[app][campaign][goals]") {
    Game g = running_game("campaign-goals-turn", save::SidecarMode::modern);
    g.session.in_game = true;
    g.session.comforts = ComfortFeatures{};
    g.session.assets.reset();  // the pictures of the strip are not needed here
    put_campaign(g.session, test::with(patient(), "\"start\": 5 }", "\"start\": 5, \"show\": \"bad.title\" }"));
    ui::ScreenStack stack;
    app::PanelsBeside beside(g.session, stack);
    beside.panels().set_art(std::make_shared<const ui::MetalArt>());
    const auto letters = [&] {
        beside.look({1280, 540}, 1);
        beside.fill();
        ui::Surface surface;
        beside.panels().draw_over_picture(surface);
        render::Rgba32Image stage{{1280, 540}, std::vector<std::uint8_t>(std::size_t{1280} * 540 * 4)};
        beside.panels().draw_strip(stage, 10);
        std::string out;
        for (const ui::ModPanelBlock& block : beside.panels().blocks()) {
            for (const ui::ModPanelBlock::Line& line : block.lines) {
                for (const ui::ModPageRow::Piece& piece : line.row.pieces) {
                    out += piece.text + " ";
                }
            }
        }
        return out;
    };
    stack.push(std::make_unique<Stands>("galaxy-map"));
    const std::string before = letters();
    INFO(before);
    REQUIRE(contains(before, "Bad 5"));
    const std::size_t shape = beside.shape();
    stack.reset(std::make_unique<Stands>("turn-battles"));
    auto game = std::make_shared<app::CampaignGame>(*g.session.campaign);
    game->state.variables[1] = 9;  // as if the turn had stored something already
    g.session.campaign = game;
    CHECK(letters() == before);
    CHECK(beside.shape() == shape);
    CHECK(beside.panels().strip() == ui::kModPanelWidth);
    stack.reset(std::make_unique<Stands>("galaxy-map"));
    CHECK(contains(letters(), "Bad 9"));
    CHECK(beside.shape() == shape);
}
