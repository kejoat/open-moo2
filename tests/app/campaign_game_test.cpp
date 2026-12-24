// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A campaign in the program (#620) without the player's data: the end of a turn, saves in the middle, a campaign that
// must not be saved, Classic without campaigns, and the proof that a game without one is the same as before.
#include "openmoo2/app/campaign_game.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <string_view>

#include "../campaign/campaign_support.hpp"
#include "../new_game_input.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"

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
    auto parsed = save::parse_save(test::synthetic_galaxy_save_bytes(7), "s.gam");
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
void put_campaign(app::Session& session, const std::string& json) {
    const auto package = campaign::open_package(test::small_files(json));
    if (!package) {
        FAIL(campaign::sentences_of(package.error()));
    }
    auto game = std::make_shared<save::SaveFile>(*session.save);
    std::vector<sim::MissionNews> news;
    auto prepared = app::prepare_campaign_map(session, *package,
                                              campaign::start_run(**package, campaign::Level::normal, 5), *game, news);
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
    const auto turn = app::campaign_turn(g.session, *state, end);
    REQUIRE(turn.has_value());
    CHECK_FALSE(end.over);
    CHECK(turn->after->state.result.empty());  // "usual_victory" is off
    put_campaign(g.session, test::with(patient(), "\"places\":", "\"usual_victory\": \"wins_map\", \"places\":"));
    end.over = true;
    end.ending = ui::EndingCase::council_won_by_self;
    CHECK(app::campaign_turn(g.session, *state, end)->after->state.result == "won");
    end.over = true;
    end.ending = ui::EndingCase::council_won_by_other;
    CHECK(app::campaign_turn(g.session, *state, end)->after->state.result == "lost");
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

TEST_CASE("campaign game: damaged parts of a save are named and the running game stays", "[app][campaign][saves]") {
    Game g = running_game("campaign-damage", save::SidecarMode::modern);
    set_money(g.session, 200);
    put_campaign(g.session, patient());
    const save::Sidecar whole = app::make_sidecar(g.session);
    REQUIRE(app::read_campaign_game(whole).has_value());
    const auto damage = [&](auto change) {
        save::Sidecar sidecar = whole;
        change(sidecar);
        const auto read = app::read_campaign_game(sidecar);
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
    damage([](save::Sidecar& s) { s.campaign_run.pop_back(); });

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
    std::vector<sim::MissionNews> news;
    const auto prepare = [&](const std::string& json) {
        const auto package = campaign::open_package(test::small_files(json));
        REQUIRE(package.has_value());
        save::SaveFile game = *g.session.save;
        const auto ready = app::prepare_campaign_map(
            g.session, *package, campaign::start_run(**package, campaign::Level::normal, 5), game, news);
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
    CHECK(prepare(test::with(test::small_campaign(), "\"size\": 0",
                             "\"size\": 0, \"fingerprint\": \"" + campaign::map_fingerprint(*state) + "\""))
              .empty());
}
