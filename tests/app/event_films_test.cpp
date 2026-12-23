// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The films of the battle step when a film cannot be played (issue #260): the program logs a warning and goes on.
// No player data: a session without data files or sound sink stands in for a missing clip.
#include "../../src/app/src/event_films.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "openmoo2/core/log.hpp"

using namespace openmoo2;

namespace {

// True when the log warned about that clip.
bool warned_about(const std::string& clip) {
    const auto lines = log::recent_lines();
    return std::ranges::any_of(lines, [&clip](const std::string& line) {
        return line.find("is skipped") != std::string::npos && line.find(clip) != std::string::npos;
    });
}

}  // namespace

TEST_CASE("event films: a clip that cannot be played is an error, never a crash", "[app][films]") {
    app::Session session;
    const auto screen = app::event_film(session, "NOSUCHCLIP");
    CHECK_FALSE(screen.has_value());
}

TEST_CASE("event films: a film that is left out logs a warning and the turn goes on", "[app][films]") {
    app::Session session;
    for (const auto kind : {sim::BattleFilm::Kind::guardian_beaten, sim::BattleFilm::Kind::planet_destroyed,
                            sim::BattleFilm::Kind::colony_devoured, sim::BattleFilm::Kind::invaders_home}) {
        const sim::BattleFilm film{.kind = kind, .empire = 0, .techs = {}};
        const auto screen = app::battle_film_screen(session, film);
        CHECK_FALSE(screen.has_value());  // nothing left to show
        CHECK(warned_about(std::string{app::battle_film_clip(kind)}));
    }
}

TEST_CASE("event films: every kind has its own clip", "[app][films]") {
    CHECK(app::battle_film_clip(sim::BattleFilm::Kind::guardian_beaten) == "ORIONFIN");
    CHECK(app::battle_film_clip(sim::BattleFilm::Kind::planet_destroyed) == "PLNTDFIN");
    CHECK(app::battle_film_clip(sim::BattleFilm::Kind::colony_devoured) == "AMEBAFIN");
    CHECK(app::battle_film_clip(sim::BattleFilm::Kind::invaders_home) == "DIMTVFIN");
}

TEST_CASE("event films: the box after the guardian lists a line per technology", "[app][films]") {
    const std::string text = app::guardian_reward_text("Hello", {"A", "B"});
    CHECK(text.starts_with("Hello"));
    CHECK(std::ranges::count(text, '\n') == 2);
}
