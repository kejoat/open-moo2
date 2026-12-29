// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several people at one computer: a recording says itself what the orders of a turn hide from the others (#1993), where
// it or a part of it begins inside a turn and behind a change that is no order. No game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/moved_settings.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "two_people.hpp"

using namespace openmoo2;
using namespace two_people;
using Kind = app::ReplayEntry::Kind;

namespace {

// Two people with a folder of data, so that the game can be recorded and watched. The second person's first two ships
// stand at the first one's home.
struct Recorded : Game {
    explicit Recorded(const std::string& folder) {
        s.files = std::make_unique<content::DataFiles>(test::make_galaxy_data(folder));
        REQUIRE(s.files->error().empty());
        app::open_assets(s);
        s.sidecar = save::Sidecar{};
        s.sidecar->mode = save::SidecarMode::modern;
        s.sidecar->options =
            sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
        s.sidecar->moved_settings = kMovedSettings;
        s.save_name = "hidden";
        s.in_game = true;
        s.first_of_april = false;  // a turn must not depend on the day of the test (#941)
        put(ships[0], theirs);
        put(ships[1], theirs);
    }

    void scrap(std::size_t ship) { order(sim::ScrapShips{.ships = {ships[ship]}}); }
    void tax(std::uint8_t percent) { order(sim::SetTaxRate{.percent = percent}); }
    void end_turn() {
        const std::string error = app::end_turn(s, {});
        INFO(error);
        REQUIRE(error.empty());
    }
    [[nodiscard]] const app::ReplayRecord& record() const { return *s.replay.record(); }
    [[nodiscard]] std::ptrdiff_t count(Kind kind) const {
        return std::ranges::count(record().entries, kind, &app::ReplayEntry::kind);
    }
};

// The fleets of the second person on the map of `viewer`.
std::string fleets(app::Session& s, std::uint16_t viewer) {
    const std::uint16_t sat = std::exchange(s.viewer, viewer);
    const auto map = app::session_galaxy_view(s);
    s.viewer = sat;
    REQUIRE(map.has_value());
    std::string out;
    for (const sim::FleetSight& f : map->fleets) {
        if (f.owner == 1) {
            out += std::to_string(f.star) + ":" + std::to_string(f.ships) + " ";
        }
    }
    return out;
}

std::unique_ptr<app::ReplayPlayer> watch(const app::Session& running, app::ReplayRecord record) {
    auto player = app::ReplayPlayer::open(running, std::move(record));
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    return std::move(*player);
}

// Plays to the end; counts the steps that end inside the turn `date`, where the first person must see `expected`.
int steps_inside(app::ReplayPlayer& player, std::uint32_t date, const std::string& expected) {
    int inside = 0;
    while (player.step()) {
        if (save::full_stardate(*player.session().save) == date) {
            INFO("behind step " << inside);
            CHECK(fleets(player.session(), 0) == expected);
            ++inside;
        }
    }
    INFO(player.problem());
    CHECK(player.problem().empty());
    CHECK(player.at_end());
    return inside;
}

}  // namespace

TEST_CASE("replay: a recording that begins inside a turn hides its orders, also when it is watched later (#1993)",
          "[app][replay][hotseat]") {
    Recorded g("openmoo2-replay-hidden-start");
    const std::string before = fleets(g.s, 0), own_before = fleets(g.s, 1);
    g.scrap(0);
    CHECK(fleets(g.s, 1) != own_before);
    g.s.replay.load(g.s, {});  // as a save without a recording is loaded
    REQUIRE(g.record().entries.size() == 1);
    CHECK(g.record().entries.front().kind == Kind::hidden);
    CHECK(app::hidden_lines(g.record().entries.front()) == save::before_orders_lines(*g.s.save));

    SECTION("an order that is taken back leaves it there") {
        g.scrap(1);
        CHECK(g.record().entries.size() == 2);
        REQUIRE(g.s.undo.take_back(g.s).has_value());
        CHECK(g.record().entries.size() == 1);
        CHECK(fleets(watch(g.s, g.record())->session(), 0) == before);
    }
    SECTION("after the turn has run") {
        g.tax(30);
        g.end_turn();
        g.end_turn();
        REQUIRE(g.s.save->before_orders.ships.empty());
        const auto saved = app::parse_replay(g.s.replay.encode(g.s, *g.s.save));
        REQUIRE(saved.has_value());
        const auto player = watch(g.s, saved->record);
        CHECK(player->turns() == 3);
        CHECK(fleets(player->session(), 0) == before);
        CHECK(fleets(player->session(), 1) != own_before);
        CHECK(player->go_to(2));
        INFO(player->problem());
        CHECK(player->problem().empty());
        CHECK(player->session().save->before_orders.ships.empty());
        CHECK(player->go_to(0));  // back at the first picture
        CHECK(fleets(player->session(), 0) == before);
    }
    SECTION("a recording from before #1993 takes it from the running game, while the turn runs (#1950)") {
        app::ReplayRecord old = g.record();
        old.entries.clear();
        CHECK(fleets(watch(g.s, old)->session(), 0) == before);
    }
}

TEST_CASE("replay: orders stay hidden behind a change and where the recording begins anew (#1993)",
          "[app][replay][hotseat]") {
    Recorded g("openmoo2-replay-hidden-middle");
    g.s.replay.load(g.s, {});
    CHECK(g.record().entries.empty());  // nothing is hidden: as before #1993
    g.tax(10);
    g.end_turn();
    const std::uint32_t date = save::full_stardate(*g.s.save);
    const std::string before = fleets(g.s, 0);
    g.scrap(0);
    CHECK(g.count(Kind::hidden) == 0);  // the replay gives the order itself and hides it
    const auto changes = g.count(Kind::change);
    g.edit([](sim::TurnState& t) { t.players.w8(0, kSeesAll, 2); });  // a change beside the orders
    g.tax(20);
    CHECK(g.count(Kind::change) == changes + 1);
    CHECK(g.count(Kind::hidden) == 0);
    g.s.replay.rules_changed(g.s);
    CHECK(g.count(Kind::program) == 1);
    CHECK(g.count(Kind::hidden) == 1);
    g.scrap(1);
    g.end_turn();
    g.end_turn();
    // At least the end of the turn before, the order, the change, the tax, the part, what is hidden, the second order.
    CHECK(steps_inside(*watch(g.s, g.record()), date, before) >= 7);

    // The first order comes out differently: +1 goes on at the part, inside the turn.
    app::ReplayRecord spoilt = g.record();
    const auto turn = std::ranges::find(spoilt.entries, Kind::turn, &app::ReplayEntry::kind);
    REQUIRE(turn != spoilt.entries.end());
    const auto order = std::ranges::find(turn, spoilt.entries.end(), Kind::order, &app::ReplayEntry::kind);
    REQUIRE(order != spoilt.entries.end());
    order->rng ^= 1U;
    const auto player = watch(g.s, spoilt);
    CHECK_FALSE(player->go_to(3));
    REQUIRE(player->goes_on_at() == 1U);
    player->aim(2);
    CHECK(player->turn() == 1);
    CHECK(player->problem().empty());
    CHECK(fleets(player->session(), 0) == before);
    CHECK(player->go_to(3));

    // The beginning is left out (other rule tables): the replay begins at the part.
    app::ReplayRecord foreign = g.record();
    foreign.rules_hash = std::string(64, 'a');
    const auto late = watch(g.s, foreign);
    CHECK_FALSE(late->notice().empty());
    CHECK(late->turns() == 3);
    CHECK(fleets(late->session(), 0) == before);
}

TEST_CASE("replay: a recording that begins with a loaded save says what is hidden (#1993)",
          "[app][replay][hotseat][saves]") {
    Recorded g("openmoo2-replay-hidden-load");
    const std::string before = fleets(g.s, 0);
    g.s.comforts.replays = false;  // the save has no recording
    g.scrap(0);
    REQUIRE_FALSE(g.s.replay.recording());
    const std::filesystem::path file = g.s.files->dir() / "HIDDEN.omsave";
    const std::string error = app::write_game_save(g.s, *g.s.save, file);
    INFO(error);
    REQUIRE(error.empty());
    g.s.comforts.replays = true;
    app::Options options;
    options.data_dir = g.s.files->dir().string();
    const auto map = app::load_into_session(options, g.s, file);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    REQUIRE(g.s.replay.recording());
    REQUIRE(g.record().entries.size() == 1);
    CHECK(g.record().entries.front().kind == Kind::hidden);
    CHECK(fleets(watch(g.s, g.record())->session(), 0) == before);
}

TEST_CASE("replay: a picture from before an order of the running turn is no reason for a warning (#2220)",
          "[app][replay][hotseat]") {
    Recorded g("openmoo2-replay-hidden-log");
    g.s.replay.load(g.s, {});
    g.scrap(0);
    log::Config config;
    config.read_env = false;
    config.recent_capacity = 4096;
    REQUIRE(log::init(config));
    const auto player = watch(g.s, g.record());
    while (player->step()) {
    }
    CHECK(player->at_end());
    bool warned = false;
    for (const std::string& line : log::recent_lines()) {
        warned = warned || line.find("does not fit the game") != std::string::npos;
    }
    CHECK_FALSE(warned);
}

// In a map of a campaign an order stands in the recording only as what it left: the replay cannot hide it by itself.
TEST_CASE("replay: an order that is recorded as a change says what it hides (#1993)", "[app][replay][hotseat]") {
    Recorded g("openmoo2-replay-hidden-change");
    auto marked = std::make_shared<save::SaveFile>(*g.s.save);
    marked->campaign_marks.players.assign(marked->players.size(), 0);
    g.s.save = std::move(marked);
    g.s.replay.load(g.s, {});
    const std::string before = fleets(g.s, 0);
    const std::uint32_t date = save::full_stardate(*g.s.save);
    g.scrap(0);
    CHECK(g.record().entries.empty());  // the next step takes what it left
    const auto saved = app::parse_replay(g.s.replay.encode(g.s, *g.s.save));
    REQUIRE(saved.has_value());
    REQUIRE(saved->record.entries.size() == 2);
    CHECK(saved->record.entries[0].kind == Kind::change);
    CHECK(saved->record.entries[1].kind == Kind::hidden);
    g.scrap(1);
    CHECK(g.count(Kind::hidden) == 1);
    g.end_turn();
    CHECK(g.count(Kind::hidden) == 2);

    const auto player = watch(g.s, g.record());
    // Between a change and the entry behind it the ship is gone for everybody; no picture is shown there.
    std::size_t seen = 0;
    while (player->step()) {
        const save::SaveFile& game = *player->session().save;
        if (const std::size_t lines = save::before_orders_lines(game).size();
            save::full_stardate(game) == date && lines > seen) {
            seen = lines;
            CHECK(fleets(player->session(), 0) == before);
        }
    }
    CHECK(seen == 2);
    CHECK(player->at_end());
}

TEST_CASE("replay: what is hidden is read back as written, and too much of it is damage (#1993)",
          "[app][replay][limits]") {
    app::ReplayRecord r;
    r.version = "1.2.3";
    r.tables = {.planet_slots = 360, .star_slots = 72, .image_size = 16};
    const std::string lines = "35000 ship 3 00ff\n35000 people 1 8 3";
    r.entries.push_back({.kind = Kind::hidden, .stardate = 35000, .rng = 5, .data = {lines.begin(), lines.end()}});
    const app::ReplayBytes bytes = app::encode_replay(r, {});
    const auto read = app::parse_replay(bytes);
    REQUIRE(read.has_value());
    CHECK(app::encode_replay(read->record, read->end) == bytes);
    CHECK(app::hidden_lines(read->record.entries.front()) ==
          std::vector<std::string>{"35000 ship 3 00ff", "35000 people 1 8 3"});
    CHECK(app::hidden_lines({.kind = Kind::order, .data = {'a'}}).empty());
    CHECK(app::hidden_lines({.kind = Kind::hidden}).empty());  // nothing is hidden any more

    r.entries.front().data.assign(save::kRemakeMaxTextSection, 'x');
    CHECK(app::parse_replay(app::encode_replay(r, {})).has_value());
    r.entries.front().data.push_back('x');
    CHECK_FALSE(app::parse_replay(app::encode_replay(r, {})).has_value());
    r.entries.front() = {.kind = static_cast<Kind>(7)};  // of a newer program
    CHECK_FALSE(app::parse_replay(app::encode_replay(r, {})).has_value());
}
