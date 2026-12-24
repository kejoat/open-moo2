// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The steps of the tutorial (#306): what ends each one, skipping, what shows where. No game data.
#include "openmoo2/core/tutorial.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/core/comfort_settings.hpp"

using namespace openmoo2;

namespace {

// A game in progress, and the number of a tutorial step.
TutorialFacts game() {
    TutorialFacts f;
    f.in_game = true;
    f.stardate = 35000;
    f.jobs = {4, 2, 2};
    f.colonies = 1;
    return f;
}

std::size_t at(TutorialStep step) {
    return static_cast<std::size_t>(step);
}

}  // namespace

TEST_CASE("tutorial: the table holds every step once, in order, with both texts", "[core][tutorial]") {
    for (std::size_t i = 0; i < kTutorialSteps; ++i) {
        const TutorialEntry& entry = tutorial_steps()[i];
        CHECK(static_cast<std::size_t>(entry.step) == i);
        CHECK_FALSE(entry.english.empty());
        CHECK_FALSE(entry.german.empty());
        CHECK(entry.english.size() <= 190);  // six lines of the box
        CHECK(entry.german.size() <= 190);
        CHECK_FALSE(entry.screens[0].screen.empty());
        for (const TutorialScreen& screen : entry.screens) {
            CHECK(screen.english.empty() == screen.german.empty());
            CHECK((screen.english.size() <= 190 && screen.german.size() <= 190));
        }
    }
}

TEST_CASE("tutorial: each step ends by what the player does", "[core][tutorial]") {
    TutorialRun run;
    TutorialFacts f;
    CHECK_FALSE(run.observe("main-menu", f));
    CHECK(run.place_on("main-menu") == TutorialPlace::new_game);
    CHECK_FALSE(run.place_on("video").has_value());
    f = game();
    CHECK(run.observe("galaxy-map", f));
    CHECK(run.index() == at(TutorialStep::look));

    CHECK_FALSE(run.observe("galaxy-map", f));
    CHECK(run.observe("star-system-popup", f));
    CHECK(run.index() == at(TutorialStep::research));

    CHECK_FALSE(run.observe("research-box", f));
    f.research_chosen = true;
    CHECK_FALSE(run.observe("research-box", f));  // not while the box is open
    CHECK(run.observe("galaxy-map", f));
    CHECK(run.index() == at(TutorialStep::build));

    CHECK_FALSE(run.observe("colony", f));
    f.first_items = 7;
    CHECK(run.observe("colony", f));
    CHECK(run.index() == at(TutorialStep::colonists));

    ++f.jobs[0];  // one more colonist is no move
    CHECK_FALSE(run.observe("colony", f));
    --f.jobs[1];
    CHECK(run.observe("colony", f));
    CHECK(run.index() == at(TutorialStep::scout));

    f.fleets_under_way = 1;
    CHECK(run.observe("galaxy-map", f));
    CHECK(run.index() == at(TutorialStep::settle));
    f.colonies = 2;
    CHECK(run.observe("galaxy-map", f));
    CHECK(run.index() == at(TutorialStep::turn));
    f.stardate += 1;
    // Nobody has been met: the talk goes by itself, the end stays.
    CHECK(run.observe("galaxy-map", f));
    CHECK(run.index() == at(TutorialStep::end));
    CHECK(run.last());
    CHECK_FALSE(run.skip());
    CHECK_FALSE(run.observe("galaxy-map", f));
}

TEST_CASE("tutorial: with an empire met the talk waits for the audience", "[core][tutorial]") {
    TutorialRun run(static_cast<int>(TutorialStep::talk));
    TutorialFacts f = game();
    f.knows_empire = true;
    CHECK_FALSE(run.observe("galaxy-map", f));
    CHECK_FALSE(run.observe("audience", f));
    CHECK(run.observe("races", f));
    CHECK(run.index() == at(TutorialStep::end));
}

TEST_CASE("tutorial: the talk says something else once its screen is open (#557)", "[core][tutorial]") {
    const TutorialRun run(static_cast<int>(TutorialStep::talk));
    for (const bool german : {false, true}) {
        CHECK(run.text_on("galaxy-map", german) == (german ? run.entry().german : run.entry().english));
        CHECK(run.text_on("races", german) != run.text_on("galaxy-map", german));
    }
    CHECK(run.text_on("races", false) != run.text_on("races", true));
}

TEST_CASE("tutorial: every step can be skipped, and an older game is measured anew", "[core][tutorial]") {
    TutorialRun run;
    for (std::size_t i = 1; i < kTutorialSteps; ++i) {
        CHECK(run.skip());
        CHECK(run.index() == i);
    }
    run.go_to(-3);
    CHECK(run.index() == 0);
    run.go_to(static_cast<int>(kTutorialSteps));
    CHECK(run.index() == 0);

    run.go_to(static_cast<int>(TutorialStep::turn));
    TutorialFacts f = game();
    CHECK_FALSE(run.observe("galaxy-map", f));
    f.stardate -= 10;  // an older save
    CHECK_FALSE(run.observe("galaxy-map", f));
    f.stardate += 1;
    f.knows_empire = true;
    CHECK(run.observe("galaxy-map", f));
    CHECK(run.index() == at(TutorialStep::talk));
}

TEST_CASE("tutorial: settings keep it, Classic has none", "[core][tutorial]") {
    ComfortSettings s;
    CHECK_FALSE(s.comforts.tutorial);
    CHECK_FALSE(s.tutorial_offered);
    s.comforts.tutorial = true;
    s.tutorial_offered = true;
    s.tutorial_step = 4;
    const ComfortParse read = parse_comfort_settings(format_comfort_settings(s));
    CHECK(read.warnings.empty());
    CHECK(read.settings.comforts.tutorial);
    CHECK(read.settings.tutorial_offered);
    CHECK(read.settings.tutorial_step == 4);
    CHECK_FALSE(effective_comfort_settings(s, true).comforts.tutorial);
    CHECK_FALSE(parse_comfort_settings("tutorial_step = 99\n").warnings.empty());
}
