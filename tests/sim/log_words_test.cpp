// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The neutral words of the log for numbers (sim/log_words.hpp). No player data.
#include "openmoo2/sim/log_words.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>

namespace sim = openmoo2::sim;

TEST_CASE("build queue codes have words", "[sim][log]") {
    CHECK(sim::queue_words(11) == "building");
    CHECK(sim::queue_words(-17) == "outpost ship");
    CHECK(sim::queue_words(-52) == "ship of design slot 2");
    CHECK(sim::queue_words(-103) == "ship record 3");
    const std::array<std::int16_t, 3> queue{-17, 11, -1};
    CHECK(sim::queue_text(queue) == "-17 outpost ship, 11 building");
}

TEST_CASE("messages, orders and winners have words", "[sim][log]") {
    const sim::Message m = sim::colony_message(sim::ColonyNote::produced, 5);
    CHECK(sim::message_words(m).starts_with("colony: production finished at planet 5 (kind 0, values 5 1"));
    CHECK(sim::order_words({.player = 0, .order = sim::ReadReport{}}) == "report marked as read");
    CHECK(sim::winner_words(-1) == "defender won");
    CHECK(sim::treaty_words(8) == "research treaty");
}
