// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// apply_turn_state, the inverse of to_turn_state (issue #174). Synthetic data only.
#include "openmoo2/save/turn_state.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {

// A synthetic save that the turn state accepts.
save::SaveFile valid_save() {
    save::Bytes b = test::synthetic_save_bytes(11);
    b[save::kDifficultyOffset] = 2;
    b[0x25B] = 40;  // colony high-water mark
    b[0x25C] = 0;
    // random owner bytes would be refused by to_turn_state: free every colony slot
    for (std::size_t c = 0; c < save::kColonySlots; ++c) {
        b[save::kColonyOffset + c * save::kColonySize] = save::kColonyFreeOwner;
    }
    auto parsed = save::parse_save(b, "s.gam");
    REQUIRE(parsed.has_value());
    return std::move(*parsed);
}

}  // namespace

TEST_CASE("turn state: an unchanged state writes a byte-identical save", "[save][turn]") {
    save::SaveFile s = valid_save();
    const auto before = save::serialize_save(s);
    REQUIRE(before.has_value());
    const auto state = save::to_turn_state(s);
    REQUIRE(state.has_value());
    REQUIRE_FALSE(save::apply_turn_state(s, *state).has_value());
    const auto after = save::serialize_save(s);
    REQUIRE(after.has_value());
    CHECK(*before == *after);
}

TEST_CASE("turn state: the event and invader options come from the settings block of the save", "[save][turn]") {
    for (const int events : {0, 1}) {
        for (const int invaders : {0, 1}) {
            auto b = *save::serialize_save(valid_save());
            b[0x30] = static_cast<std::uint8_t>(events);
            b[0x101] = static_cast<std::uint8_t>(invaders);
            const auto parsed = save::parse_save(b, "s.gam");
            REQUIRE(parsed.has_value());
            const auto state = save::to_turn_state(*parsed);
            REQUIRE(state.has_value());
            CHECK(state->event_world.opt_events == events);
            CHECK(state->event_world.opt_invaders == invaders);
        }
    }
}

TEST_CASE("turn state: changed tables, stardate, generator and globals reach the save", "[save][turn]") {
    save::SaveFile s = valid_save();
    auto state = save::to_turn_state(s);
    REQUIRE(state.has_value());
    state->stardate = 35042;
    state->colonies.w8(3, 0x10, state->colonies.u8(3, 0x10) + 1);
    state->rng.set_seed(0xCAFEF00DU);
    state->event_world.last_event = 35040;
    state->event_world.delay = 4;
    state->council.next_turn = 30;
    state->invaders.pressure = -3;
    state->invaders.defense[0] = 7;
    state->invaders.built[8] = 8;
    state->invaders.deployed[8] = 9;
    state->invaders.stopped = 1;
    state->invaders.last_attack = 35041;
    state->colonise_done[0] = 0x21;
    state->colonise_done[8] = 0x80;
    state->spy_reports.clear();  // the synthetic save's bytes are random
    state->spy_reports.push_back({1, 2, 0, 1, 0xFF, 3, 9, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7});
    state->spy_reports.push_back({2, 0xFF, 0xFF, 0, 1, 0, 109, 1});
    REQUIRE_FALSE(save::apply_turn_state(s, *state).has_value());

    const auto again = save::to_turn_state(s);
    REQUIRE(again.has_value());
    CHECK(again->stardate == 35042);
    CHECK(s.header.stardate_x10 == 35042);
    CHECK(again->colonies.u8(3, 0x10) == state->colonies.u8(3, 0x10));
    CHECK(again->rng.seed() == 0xCAFEF00DU);
    CHECK(again->event_world.last_event == 35040);
    CHECK(again->event_world.delay == 4);
    CHECK(again->council.next_turn == 30);
    CHECK(again->invaders == state->invaders);
    CHECK(again->colonise_done[0] == 0x21);
    CHECK(again->colonise_done[8] == 0x80);
    CHECK(again->spy_reports == state->spy_reports);
    // The count and the records stand where the original keeps them (docs/re/formats/save.md).
    const auto bytes = save::serialize_save(s);
    REQUIRE(bytes.has_value());
    CHECK((*bytes)[save::kSpyReportCountOffset] == 2);
    CHECK((*bytes)[save::kSpyReportsOffset] == 1);
    CHECK((*bytes)[save::kSpyReportsOffset + 18] == 7);
    CHECK((*bytes)[save::kSpyReportsOffset + 19 + 6] == 109);

    // More records than the list holds are cut off; a shorter list writes the count back.
    state->spy_reports.resize(1);
    REQUIRE_FALSE(save::apply_turn_state(s, *state).has_value());
    const auto one = save::to_turn_state(s);
    REQUIRE(one.has_value());
    CHECK(one->spy_reports.size() == 1);
}

// The writer compares blocks of bytes: nothing at their edges or in a last short one is lost (#2122).
TEST_CASE("turn state: a changed byte reaches the save wherever it stands in its table", "[save][turn]") {
    const save::SaveFile game = valid_save();
    auto state = save::to_turn_state(game);
    REQUIRE(state.has_value());
    const auto change = [](sim::RecordTable& table) {
        auto& bytes = table.bytes();
        REQUIRE(bytes.size() > 600);
        for (const std::size_t at : {std::size_t{0}, std::size_t{255}, std::size_t{256}, std::size_t{511},
                                     bytes.size() - 257, bytes.size() - 1}) {
            bytes[at] ^= 0x01;
        }
    };
    for (sim::RecordTable* table : {&state->players, &state->colonies, &state->planets, &state->stars, &state->leaders,
                                    &state->events, &state->ships}) {
        change(*table);
    }
    save::SaveFile written = game;
    REQUIRE_FALSE(save::apply_turn_state(written, *state).has_value());
    const auto read = save::to_economy_state(written);
    REQUIRE(read.has_value());
    CHECK((read->players.bytes() == state->players.bytes()));
    CHECK((read->colonies.bytes() == state->colonies.bytes()));
    CHECK((read->planets.bytes() == state->planets.bytes()));
    CHECK((read->stars.bytes() == state->stars.bytes()));
    CHECK((read->leaders.bytes() == state->leaders.bytes()));
    CHECK((read->events.bytes() == state->events.bytes()));
    CHECK((read->ships.bytes() == state->ships.bytes()));
}

TEST_CASE("turn state: a bad count or stardate leaves the save unchanged", "[save][turn]") {
    save::SaveFile s = valid_save();
    const auto before = save::serialize_save(s);
    REQUIRE(before.has_value());
    auto state = save::to_turn_state(s);
    REQUIRE(state.has_value());
    state->num_ships = 9999;
    const auto err = save::apply_turn_state(s, *state);
    REQUIRE(err.has_value());
    CHECK(err->code == save::SaveErrorCode::count_out_of_range);
    CHECK(*save::serialize_save(s) == *before);
    state->num_ships = 3;
    state->stardate = -1;
    const auto err2 = save::apply_turn_state(s, *state);
    REQUIRE(err2.has_value());
    CHECK(err2->code == save::SaveErrorCode::value_out_of_range);
}

TEST_CASE("fleets: a ship slot of the save finds its fleet in the map view past free slots", "[save][fleets]") {
    save::SaveFile s = valid_save();
    s.ships.assign(4, save::Ship{});
    s.ships[0].mode = 5;  // gone
    s.ships[1].mode = 0;
    s.ships[2].mode = 5;  // gone
    s.ships[3].mode = 0;
    sim::GalaxyView view;
    view.fleets.resize(2);
    view.fleets[0].members = {0};  // the view counts the ships on the map only
    view.fleets[1].members = {1};
    CHECK(save::fleet_of_slot(s, view, 1) == std::optional<std::size_t>{0});
    CHECK(save::fleet_of_slot(s, view, 3) == std::optional<std::size_t>{1});
    CHECK_FALSE(save::fleet_of_slot(s, view, 0));
    CHECK_FALSE(save::fleet_of_slot(s, view, 4));
    // and back: the first ship of a fleet as a slot of the save
    CHECK(save::slot_of_fleet(s, view.fleets[0]) == std::optional<std::uint16_t>{1});
    CHECK(save::slot_of_fleet(s, view.fleets[1]) == std::optional<std::uint16_t>{3});
    view.fleets[1].members = {2};
    CHECK_FALSE(save::slot_of_fleet(s, view.fleets[1]));
    view.fleets[1].members.clear();
    CHECK_FALSE(save::slot_of_fleet(s, view.fleets[1]));
}

TEST_CASE("turn state: an agreed war survives until the turn, only loading the original's file forgets it",
          "[save][turn]") {
    constexpr int kPendingWar = 0x897;
    save::SaveFile s = valid_save();
    auto state = save::to_turn_state(s);
    REQUIRE(state.has_value());
    REQUIRE(state->num_players >= 2);
    state->players.w8(1, kPendingWar, 0);
    REQUIRE_FALSE(save::apply_turn_state(s, *state).has_value());
    const auto in_game = save::to_turn_state(s);
    REQUIRE(in_game.has_value());
    CHECK(in_game->players.u8(1, kPendingWar) == 0);

    // The map was zoomed in when the file was saved; after loading it shows the whole galaxy (#1150).
    s.tail[save::kWholeGalaxyScaleOffset - save::kTailOffset] = 20;
    s.tail[save::kWholeGalaxyScaleOffset - save::kTailOffset + 1] = 0;
    s.tail[save::kViewScaleOffset - save::kTailOffset] = 10;
    s.tail[save::kViewScaleOffset - save::kTailOffset + 1] = 0;
    save::apply_load_fixups(s);
    const auto loaded = save::to_turn_state(s);
    REQUIRE(loaded.has_value());
    CHECK(loaded->players.u8(1, kPendingWar) == 0xFF);
    CHECK(loaded->map_scale == 20);
}
