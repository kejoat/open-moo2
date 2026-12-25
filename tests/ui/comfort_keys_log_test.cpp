// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The keys of the message log (#293) and of "run turns" (#294). No game data.
#include <catch2/catch_test_macros.hpp>

#include "openmoo2/ui/comfort_keys.hpp"

using namespace openmoo2;
using ui::ComfortAction;

namespace {
// Input events for the screen under test.
ui::InputEvent letter(char c, bool shift = false) {
    ui::InputEvent e;
    e.key = ui::Key::character;
    e.character = c;
    e.shift = shift;
    return e;
}
}  // namespace

TEST_CASE("comfort keys: M opens the log and Shift + T runs turns, on the map only", "[ui][comforts][log]") {
    ComfortFeatures on;
    on.run_turns = true;
    CHECK(ui::comfort_action("galaxy-map", letter('m'), on) == ComfortAction::message_log);
    CHECK(ui::comfort_action("galaxy-map", letter('t', true), on) == ComfortAction::run_turns);
    CHECK(ui::comfort_action("galaxy-map", letter('t'), on) == ComfortAction::end_turn);
    CHECK_FALSE(ui::comfort_action("colonies-list", letter('m'), on));
    CHECK_FALSE(ui::comfort_action("message-log", letter('m'), on));  // the log closes itself
    CHECK_FALSE(ui::comfort_action("fleet-panel", letter('t', true), on));
}

TEST_CASE("comfort keys: each has its own switch, Classic has none of them", "[ui][comforts][log]") {
    ComfortFeatures c;
    c.message_log = false;
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('m'), c));
    CHECK(ui::comfort_action("galaxy-map", letter('t', true), c) == ComfortAction::end_turn);  // off at first (S132)
    c.run_turns = true;
    CHECK(ui::comfort_action("galaxy-map", letter('t', true), c) == ComfortAction::run_turns);

    const ComfortFeatures classic = ComfortFeatures::none();
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('m'), classic));
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('t', true), classic));
}

TEST_CASE("comfort keys: the list of keys names both", "[ui][comforts][log]") {
    bool log = false;
    bool run = false;
    for (const ui::KeyHelp& line : ui::key_help()) {
        log = log || (line.keys_english == "M" && line.on == &ComfortFeatures::message_log);
        run = run || (line.keys_english == "Shift + T" && line.on == &ComfortFeatures::run_turns);
        CHECK_FALSE(line.german.empty());
    }
    CHECK(log);
    CHECK(run);
}
