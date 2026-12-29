// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A saved game with more than 256 planets gets longer tables when it is loaded (#1789): its recording goes on and can
// be watched from the first turn. And a game of the Remake that Classic loads is calculated by the numbers of the
// Remake
// (#1791, docs/design/modes.md). Made-up data only.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "running_game.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr auto kClassic = save::SidecarMode::classic;
constexpr auto kRemake = save::SidecarMode::modern;
constexpr std::size_t kMore = save::kPlanetSlots + 5;

// A game of four in a huge galaxy with planets in abundance, in the tables every program made until now.
save::SaveFile crowded_game() {
    constexpr std::uint32_t kSeed = 1789;
    auto in = test::make_input(4, 3, 1, kSeed);
    auto settings = sim::new_game_galaxy_settings(in.settings, in.start, test::rules().leaders, kSeed);
    settings.options = sim::galaxy_options_from(std::vector<std::string>{"opt.galaxy.abundant_planets"});
    auto made = sim::generate_galaxy(test::rules().galaxy, test::synthetic_inputs(), settings);
    REQUIRE(made.has_value());
    REQUIRE(made->planets.size() > 256);
    in.galaxy = std::move(*made);
    auto built = save::build_new_game_save(in, "crowded");
    REQUIRE(built.has_value());
    REQUIRE(built->planets.size() == save::kPlanetSlots);
    return std::move(*built);
}

// A program of one mode without a game. The folders are those of `at`.
std::unique_ptr<app::Session> program(const test::saves::Game& at, save::SidecarMode mode,
                                      DataLanguage texts = DataLanguage::automatic) {
    auto s = std::make_unique<app::Session>();
    s->data_language = texts;
    s->rules = std::make_shared<content::GameRules>(test::rules());
    s->game_mode = mode;
    s->program_mode = mode;
    s->save_dir = at.root;
    s->comforts.replays = true;
    if (mode == kClassic) {
        s->comforts = ComfortFeatures::none();
    }
    return s;
}

void load(const test::saves::Game& at, app::Session& s, const fs::path& file) {
    const auto map = app::load_into_session(at.options, s, file);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
}

void save_as(const app::Session& s, const fs::path& file) {
    const std::string error = app::write_game_save(s, *s.save, file);
    INFO(error);
    REQUIRE(error.empty());
}

void tax(app::Session& s, int percent) {
    const auto r = app::issue_command(
        s, sim::Command{.player = 0, .order = sim::SetTaxRate{.percent = static_cast<std::uint8_t>(percent)}});
    INFO(r.message);
    REQUIRE(r.ok());
}

void end_turns(app::Session& s, int turns) {
    for (int k = 0; k < turns; ++k) {
        tax(s, 10 * (k % 4));
        const std::string error = app::end_turn(s);
        INFO(error);
        REQUIRE(error.empty());
        s.pending_reports.clear();
        s.pending_news.clear();
        s.pending_effects.clear();
        s.pending_invaders.reset();
        s.pending_summary = false;
    }
}

// Watches the whole recording of the running game: to the end, back to turn `middle` and to the end again.
void watch_all(const app::Session& s, std::size_t turns, std::size_t middle) {
    auto opened = app::ReplayPlayer::open(s);
    INFO((opened ? std::string{} : opened.error()));
    REQUIRE(opened.has_value());
    app::ReplayPlayer& player = **opened;
    INFO(player.notice());
    CHECK(player.notice().empty());
    REQUIRE(player.turns() == turns + 1);
    for (const std::size_t to : {turns, middle, turns, std::size_t{0}, turns}) {
        const bool there = player.go_to(to);
        INFO("turn " << to << ": " << player.problem());
        REQUIRE(there);
        REQUIRE(player.problem().empty());
    }
    while (player.step()) {
    }
    CHECK(player.problem().empty());
    CHECK((*save::serialize_save(*player.session().save, "a") == *save::serialize_save(*s.save, "b")));
}

// The folders and options of a program with a synthetic game.
test::saves::Game folders(const std::string& name) {
    test::saves::Game g = test::saves::running_game(name, kRemake);
    fs::create_directories(g.root);
    return g;
}

// The running game becomes `game`, with the recommended rules, and is recorded from here on.
void begin(app::Session& s, save::SaveFile game) {
    s.sidecar = save::Sidecar{.mode = kRemake};
    s.sidecar->options =
        sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
    s.sidecar->moved_settings = kMovedSettings;
    s.save = std::make_shared<const save::SaveFile>(std::move(game));
    s.first_of_april = false;
    s.comforts.replays = true;
    s.replay.load(s, {});
    REQUIRE(s.replay.recording());
}

}  // namespace

TEST_CASE("longer tables: a loaded game keeps its recording and is watched from the first turn (#1789)",
          "[app][replay][limits][saves]") {
    test::saves::Game g = folders("openmoo2-longer-tables");
    begin(g.session, crowded_game());
    end_turns(g.session, 4);
    tax(g.session, 30);  // an order in the turn that is saved
    const fs::path first = g.root / "SAVE1.omsave", second = g.root / "SAVE2.omsave", third = g.root / "SAVE3.omsave";
    save_as(g.session, first);

    // Classic loads a game of the Remake as well, and its recording goes on unseen.
    for (const auto mode : {kRemake, kClassic}) {
        INFO("loaded by " << (mode == kClassic ? "Classic" : "the Remake"));
        const auto s = program(g, mode);
        load(g, *s, first);
        REQUIRE(s->game_is_remake());
        CHECK(s->save->planets.size() == kMore);
        SECTION(mode == kClassic ? "played on in Classic" : "played on in the Remake") {
            s->first_of_april = false;
            end_turns(*s, 3);
            save_as(*s, second);
            const auto again = program(g, kRemake);
            load(g, *again, second);
            CHECK(again->save->planets.size() == kMore);
            REQUIRE(again->replay.record() != nullptr);
            CHECK(again->replay.record()->tables.planet_slots == save::kPlanetSlots);
            CHECK(app::last_tables(*again->replay.record()).planet_slots == kMore);
            watch_all(*again, 7, 2);
        }
        SECTION(mode == kClassic ? "saved at once in Classic" : "saved at once in the Remake") {
            save_as(*s, second);
            const auto again = program(g, kRemake);
            load(g, *again, second);
            watch_all(*again, 4, 1);
            again->first_of_april = false;
            end_turns(*again, 1);
            save_as(*again, third);
            const auto last = program(g, kRemake);
            load(g, *last, third);
            watch_all(*last, 5, 4);
        }
        SECTION(mode == kClassic ? "an order taken back in Classic" : "an order taken back in the Remake") {
            const app::ReplayRecorder::Mark mark = s->replay.mark();
            const auto before = s->save;
            tax(*s, 0);
            s->save = before;
            s->replay.back_to(mark);
            end_turns(*s, 1);
            save_as(*s, second);
            const auto again = program(g, kRemake);
            load(g, *again, second);
            watch_all(*again, 5, 3);
        }
    }
}

// The same load turns the names over and gives longer tables: the second part has to begin with the turned names.
TEST_CASE("longer tables: a game that goes on with other data is watched to its end (#2149, #1789)",
          "[app][replay][limits][saves][names]") {
    test::saves::Game g = folders("openmoo2-longer-letters");
    begin(g.session, crowded_game());
    {
        auto next = std::make_shared<save::SaveFile>(*g.session.save);
        next->stars[0].name = "M\xFCll #1";
        g.session.save = std::move(next);
    }
    g.session.replay.reset();
    g.session.replay.load(g.session, {});
    g.session.names_unknown = false;  // a game begun here, with English data
    end_turns(g.session, 2);
    const fs::path first = g.root / "SAVE1.omsave", second = g.root / "SAVE2.omsave";
    save_as(g.session, first);
    fs::copy_file(g.data / "ESTRINGS.LBX", g.data / "ESTRGERM.LBX");
    fs::copy_file(g.data / "HESTRNGS.LBX", g.data / "HGSTRNGS.LBX");
    const auto german = program(g, kRemake, DataLanguage::german);
    load(g, *german, first);
    CHECK(german->save->planets.size() == kMore);
    CHECK(app::data_name(*german, german->save->stars[0].name) == "Müll #1");
    CHECK(german->save->stars[0].name != "M\xFCll #1");
    save_as(*german, second);
    const auto again = program(g, kRemake, DataLanguage::english);
    load(g, *again, second);
    CHECK(again->save->stars[0].name == "M\xFCll #1");
    again->first_of_april = false;
    end_turns(*again, 1);
    watch_all(*again, 3, 1);
}

// The part with the longer tables comes inside a turn: what its orders hide stands behind it (#1993).
TEST_CASE("longer tables: what the orders of a turn hide goes along (#1993)", "[app][replay][hotseat][saves]") {
    test::saves::Game g = folders("openmoo2-longer-tables-hidden");
    save::SaveFile game = crowded_game();
    save::set_game_mode(game, save::GameMode::hotseat);
    begin(g.session, std::move(game));
    const auto& ships = g.session.save->ships;
    const auto ship = std::ranges::find_if(ships, [](const save::Ship& s) { return s.owner == 0 && s.mode == 0; });
    REQUIRE(ship != ships.end());
    const auto slot = static_cast<std::uint16_t>(ship - ships.begin());
    REQUIRE(app::issue_command(g.session, {.player = 0, .order = sim::ScrapShips{.ships = {slot}}}).ok());
    REQUIRE(save::before_orders_lines(*g.session.save).size() == 1);
    const fs::path file = g.root / "SAVE1.omsave";
    save_as(g.session, file);

    const auto s = program(g, kRemake);
    load(g, *s, file);
    REQUIRE(s->save->planets.size() == kMore);
    const auto behind_part = [](const app::ReplayRecord& r) {
        const auto part = std::ranges::find(r.entries, app::ReplayEntry::Kind::program, &app::ReplayEntry::kind);
        REQUIRE(part != r.entries.end());
        REQUIRE(part + 1 != r.entries.end());
        CHECK(app::hidden_lines(*(part + 1)).size() == 1);
    };
    // Saved at once, and played on.
    const auto saved = app::parse_replay(s->replay.encode(*s, *s->save));
    REQUIRE(saved.has_value());
    behind_part(saved->record);
    tax(*s, 0);
    REQUIRE(s->replay.record() != nullptr);
    behind_part(*s->replay.record());
}

// A hot seat: the ships that the others must not miss yet stand in notes beside the game. They are read before the
// names are turned over, and the recording has them behind the part that begins with the turned names.
TEST_CASE("longer tables: ships that an order took off the map keep the letters of their names (#2149, #1993)",
          "[app][replay][hotseat][saves][names]") {
    test::saves::Game g = folders("openmoo2-longer-letters-hidden");
    save::SaveFile game = crowded_game();
    save::set_game_mode(game, save::GameMode::hotseat);
    const auto ship = std::ranges::find_if(game.ships, [](const save::Ship& s) { return s.owner == 0 && s.mode == 0; });
    REQUIRE(ship != game.ships.end());
    ship->name = "M\xFCll";
    const auto slot = static_cast<std::uint16_t>(ship - game.ships.begin());
    begin(g.session, std::move(game));
    g.session.names_unknown = false;  // a game begun here, with English data
    REQUIRE(app::issue_command(g.session, {.player = 0, .order = sim::ScrapShips{.ships = {slot}}}).ok());
    const fs::path file = g.root / "SAVE1.omsave";
    save_as(g.session, file);
    fs::copy_file(g.data / "ESTRINGS.LBX", g.data / "ESTRGERM.LBX");
    fs::copy_file(g.data / "HESTRNGS.LBX", g.data / "HGSTRNGS.LBX");
    const auto german = program(g, kRemake, DataLanguage::german);
    load(g, *german, file);
    const save::GoneShip* gone = save::gone_ship(*german->save, slot);
    REQUIRE(gone != nullptr);
    CHECK(gone->record.name == "M#ll");
    const auto saved = app::parse_replay(german->replay.encode(*german, *german->save));
    REQUIRE(saved.has_value());
    const auto& entries = saved->record.entries;
    const auto part = std::ranges::find(entries, app::ReplayEntry::Kind::program, &app::ReplayEntry::kind);
    REQUIRE(part != entries.end());
    REQUIRE(part + 1 != entries.end());
    CHECK(app::hidden_lines(*(part + 1)) == save::before_orders_lines(*german->save));
}

// Two things at the same load: a number that leads nowhere is put right (#1386), and another program goes on (#1102).
TEST_CASE("longer tables: a game that is mended or comes from an older program is watched to its end (#1789, #1386)",
          "[app][replay][limits][saves]") {
    constexpr int kOfficer = 0x74, kShipMode = 0x64;
    for (const bool broken : {false, true}) {
        for (const bool older : {false, true}) {
            INFO("a ship with officer 200 " << broken << ", an older program " << older);
            test::saves::Game g = folders("openmoo2-longer-mended");
            begin(g.session, crowded_game());
            end_turns(g.session, 2);
            const fs::path first = g.root / "SAVE1.omsave", second = g.root / "SAVE2.omsave";
            if (broken) {
                auto t = save::to_turn_state(*g.session.save, "mended");
                REQUIRE(t.has_value());
                int ship = 0;
                while (ship < t->num_ships && t->ships.u8(ship, kShipMode) != 0) {
                    ++ship;
                }
                REQUIRE(ship < t->num_ships);
                t->ships.w16(ship, kOfficer, 200);
                auto next = std::make_shared<save::SaveFile>(*g.session.save);
                REQUIRE_FALSE(save::apply_turn_state(*next, *t, "mended").has_value());
                g.session.save = std::move(next);
            }
            save_as(g.session, first);
            if (older) {
                auto read = save::load_save_with_sidecar(first);
                REQUIRE(read.has_value());
                REQUIRE(read->sidecar.has_value());
                auto replay = app::parse_replay(read->sidecar->replay);
                REQUIRE(replay.has_value());
                replay->record.version = "0.1.0 build 0123456789 turns 1";
                read->sidecar->replay = app::encode_replay(replay->record, replay->end);
                const auto file = save::from_original_save(read->save, read->sidecar, save::kOriginNewGame, "");
                REQUIRE(file.has_value());
                REQUIRE(save::write_remake_save_file(first, *file).has_value());
            }
            const auto s = program(g, kRemake);
            load(g, *s, first);
            CHECK(s->save->planets.size() == kMore);
            s->first_of_april = false;
            end_turns(*s, 2);
            save_as(*s, second);
            const auto again = program(g, kRemake);
            load(g, *again, second);
            auto opened = app::ReplayPlayer::open(*again);
            INFO((opened ? std::string{} : opened.error()));
            REQUIRE(opened.has_value());
            app::ReplayPlayer& player = **opened;
            CHECK(player.notice().empty() != older);  // it says that another version recorded the beginning
            REQUIRE(player.turns() == 5);
            CHECK(player.go_to(2));
            if (broken) {  // the broken number cannot be played; the replay stops there and goes on behind it
                CHECK_FALSE(player.go_to(3));
                CHECK(player.goes_on_at() == 2U);
            }
            const bool there = player.go_to(4);
            INFO(player.problem());
            REQUIRE(there);
            while (player.step()) {
            }
            CHECK(player.problem().empty());
            CHECK((*save::serialize_save(*player.session().save, "a") == *save::serialize_save(*again->save, "b")));
        }
    }
}

TEST_CASE("longer tables: a game of the Remake counts in full when Classic plays it (#1791)",
          "[app][mode][classic][limits]") {
    constexpr int kLeft = 5, kSecond = 7;
    test::saves::Game g = folders("openmoo2-whole-numbers-classic");
    begin(g.session, crowded_game());
    {
        // The first empire's home star needs 38,935 research in 13 turns.
        auto next = std::make_shared<save::SaveFile>(*g.session.save);
        auto t = save::to_turn_state(*next, "nova");
        REQUIRE(t.has_value());
        int home = 0;
        while (t->colonies.i8(home, 0) != 0) {
            ++home;
        }
        t->events.w8(sim::kSupernova, 0, 0);
        t->events.w8(sim::kSupernova, 1, sim::ev_running);
        t->events.w8(sim::kSupernova, 2, 13);
        t->events.w16(sim::kSupernova, 3, t->planets.u8(t->colonies.i16(home, 2), 2));
        t->events.w16(sim::kSupernova, kLeft, 38935);
        t->events.w16(sim::kSupernova, kSecond, 0x8000);
        REQUIRE_FALSE(save::apply_turn_state(*next, *t, "nova").has_value());
        g.session.save = std::move(next);
    }
    const fs::path file = g.root / "SAVE1.omsave", after = g.root / "SAVE2.omsave";
    save_as(g.session, file);
    for (const auto mode : {kRemake, kClassic}) {
        INFO("played by " << (mode == kClassic ? "Classic" : "the Remake"));
        const auto s = program(g, mode);
        load(g, *s, file);
        CHECK(app::play_rules(*s)->events.whole_numbers);
        s->first_of_april = false;
        end_turns(*s, 1);
        const auto t = save::to_turn_state(*s->save, "nova");
        REQUIRE(t.has_value());
        CHECK(t->events.u8(sim::kSupernova, 1) != sim::ev_done_news);
        const int left = sim::work_left(t->events.i16(sim::kSupernova, kLeft), t->events.i16(sim::kSupernova, kSecond));
        CHECK(left > 38000);
        CHECK(left <= 38935);
        save_as(*s, after);
        const auto again = program(g, kRemake);
        load(g, *again, after);
        watch_all(*again, 1, 0);
        fs::remove(after);
    }
}

TEST_CASE("longer tables: an original save with a supernova is taken over with the number it has (#1791)",
          "[app][saves][limits]") {
    // 2,521 research in 13 turns: the original writes 32,773 into both values, below zero in the first one and like the
    // Remake's mark in the second one.
    constexpr int kWritten = 2521 * 13, kLeft = 5, kSecond = 7;
    REQUIRE(sim::long_work(kWritten));
    test::saves::Game g = test::saves::running_game("openmoo2-false-mark", kClassic);
    fs::create_directories(g.root);
    auto next = std::make_shared<save::SaveFile>(*g.session.save);
    auto t = save::to_turn_state(*next, "nova");
    REQUIRE(t.has_value());
    t->events.w8(sim::kSupernova, 1, sim::ev_running);
    t->events.w16(sim::kSupernova, 3, 0);
    t->events.w16(sim::kSupernova, kLeft, kWritten);
    t->events.w16(sim::kSupernova, kSecond, kWritten);
    REQUIRE_FALSE(save::apply_turn_state(*next, *t, "nova").has_value());
    g.session.save = std::move(next);
    const fs::path file = g.root / "SAVE1.GAM";
    save_as(g.session, file);
    const auto second_of = [](const app::Session& s) {
        const auto state = save::to_turn_state(*s.save, "nova");
        REQUIRE(state.has_value());
        CHECK(state->events.i16(sim::kSupernova, kLeft) == kWritten - 65536);
        return state->events.u16(sim::kSupernova, kSecond);
    };
    const auto remake = program(g, kRemake);
    load(g, *remake, file);
    CHECK_FALSE(sim::long_work(second_of(*remake)));
    // The same file with the companion of a game of the Remake, as an older program exported it: in Classic, too, it
    // is calculated by the numbers of the Remake.
    const fs::path exported = g.root / "SAVE2.GAM";
    save::Sidecar companion = app::make_sidecar(g.session);
    companion.mode = kRemake;
    const std::string error = save::write_save_with_sidecar(exported, *g.session.save, companion);
    INFO(error);
    REQUIRE(error.empty());
    const auto in_classic = program(g, kClassic);
    load(g, *in_classic, exported);
    REQUIRE(in_classic->game_is_remake());
    CHECK_FALSE(sim::long_work(second_of(*in_classic)));
    // Classic changes nothing in a game of its own.
    const auto classic = program(g, kClassic);
    load(g, *classic, file);
    CHECK(second_of(*classic) == kWritten);
}
