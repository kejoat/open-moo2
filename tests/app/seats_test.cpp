// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Who sits at the computer (app::human_at_computer, #567) and what follows from it without pictures: the name of a save
// (#572), the last star of a game (#571). Synthetic data; the screens: seats_data_test.cpp.
#include "openmoo2/save/seats.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <utility>

#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/save_slots.hpp"

using namespace openmoo2;

namespace {

// A session with a game of `humans` humans, nobody at the computer yet.
app::Session game_of(int humans, save::SidecarMode mode = save::SidecarMode::modern) {
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    parsed->header.stardate_x10 = 35124;
    save::set_game_mode(*parsed, humans > 1 ? save::GameMode::hotseat : save::GameMode::single);
    for (std::size_t p = 0; p < parsed->players.size(); ++p) {
        parsed->players[p].leader = "Ann";
        parsed->players[p].race = "Testers";
        parsed->players[p].raw[save::kSeatEliminatedOffset] = p < 5 ? 0 : 1;
        parsed->players[p].raw[save::kSeatControlOffset] = static_cast<int>(p) < humans ? save::kHumanControl : 0;
    }
    parsed->header.raw[0x2B] = parsed->header.raw[0x2C] = 0;  // the upper half of the date, noise in the made-up save
    app::Session s;
    s.save = std::make_shared<save::SaveFile>(std::move(*parsed));
    s.game_mode = mode;
    s.program_mode = mode;
    s.viewer = 0;
    s.in_game = true;
    return s;
}

}  // namespace

TEST_CASE("seats: one human always sits there, of several the one who sat down or is asked", "[app][hotseat]") {
    CHECK_FALSE(app::human_at_computer(app::Session{}).has_value());
    CHECK(app::human_at_computer(game_of(1)) == 0);
    for (const int humans : {2, 3}) {
        app::Session s = game_of(humans);
        CHECK_FALSE(app::human_at_computer(s).has_value());  // loaded, nobody has sat down
        s.seats = std::make_shared<app::SeatMemory>();
        CHECK_FALSE(app::human_at_computer(s).has_value());
        s.seats->at_computer = 1;
        CHECK(app::human_at_computer(s) == 1);  // not the viewer
        s.seats->window_for = -1;               // what everybody may see
        CHECK_FALSE(app::human_at_computer(s).has_value());
        s.seats->window_for = 0;  // the turn asks another one
        CHECK(app::human_at_computer(s) == 0);
    }
}

TEST_CASE("seats: after a turn that failed the human of the map finds his own drawer", "[app][hotseat]") {
    app::Session s = game_of(3);
    s.seats = std::make_shared<app::SeatMemory>();
    s.seats->window_for = -1;
    s.seats->views[2].shown_star = 7;
    s.viewer = 2;
    s.shown_star = 4;
    app::sit_down_at_map(s);
    CHECK(app::human_at_computer(s) == 2);
    CHECK(s.shown_star == 7);
    s.shown_star = 9;
    s.seats->window_for = -1;
    app::sit_down_at_map(s);  // his drawer is open already: nothing is put back
    CHECK(s.shown_star == 9);
}

TEST_CASE("seats: the name a save gets by itself tells nothing about an empire when several humans play",
          "[app][saves][hotseat]") {
    for (const int humans : {2, 3}) {
        app::Session s = game_of(humans);
        CHECK(app::default_save_name(s) == "Turn 125, stardate 3512.4");
        s.language = Language::german;
        CHECK(app::default_save_name(s) == "Spielzug 125, Sternzeit 3512,4");
        app::Session classic = game_of(humans, save::SidecarMode::classic);
        CHECK(app::default_save_name(classic).starts_with("Ann, Testers, "));
    }
    app::Session alone = game_of(1);
    CHECK(app::default_save_name(alone).starts_with("Ann, Testers, "));
}

TEST_CASE("seats: another game does not start with the star of the last one, except in Classic", "[app][hotseat]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        app::Session s = game_of(2, mode);
        s.shown_star = 5;
        s.forget_game();
        CHECK(s.shown_star == (mode == save::SidecarMode::classic ? 5 : -1));
    }
}
