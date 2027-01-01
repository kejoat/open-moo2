// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Small campaigns as text for the tests (#620): a complete one, and the same with one part replaced.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/sim/campaign_fleet.hpp"

namespace openmoo2::test {

// A valid campaign with one map and two endings, a line per part.
inline std::string small_campaign() {
    return R"({
"format": "openmoo2-campaign", "format_version": "1.0",
"package": { "id": "test.small", "version": "1.0.0", "title": "title", "authors": [{ "name": "A" }], "licence": "CC0", "languages": ["en", "de"], "default_language": "en" },
"start": "first",
"player": { "race": 3, "banner": 2 },
"variables": [{ "id": "met", "type": "flag" }, { "id": "trust", "type": "counter", "min": 0, "max": 10, "start": 5 }],
"nodes": [
{ "id": "first", "kind": "map", "title": "first.title",
"galaxy": { "source": "generated", "seed": 7, "size": 0 },
"empires": [{ "id": "rival", "control": "computer" }, { "id": "player", "control": "human" }, { "id": "third", "control": "computer" }],
"places": [{ "id": "gate", "star": 3 }],
"goals": [
{ "id": "hold", "need": "required", "points": 100, "when": { "is": "owns_systems", "who": "player", "count": 3 }, "hold_turns": 2, "until_turn": { "easy": 30, "normal": 20, "hard": 10 } },
{ "id": "rich", "need": "optional", "points": 40, "when": { "is": "treasury", "who": "player", "at_least": 500 } }],
"failures": [{ "id": "gate_lost", "when": { "is": "owns_star", "who": "rival", "place": "gate" }, "hold_turns": 2 }],
"triggers": [{ "id": "hello", "when": { "is": "turn_reached", "turn": 3 }, "then": [{ "do": "message", "from": "rival", "text": "hello" }] }],
"medals": { "gold_turns": 5, "silver_turns": 10 },
"links": [{ "on": "won", "to": "good" }, { "on": "lost", "to": "bad" }] },
{ "id": "good", "kind": "ending", "title": "good.title", "result": "victory", "points": 50 },
{ "id": "bad", "kind": "ending", "title": "bad.title", "result": "defeat" }
] })";
}

// The text with the one place `from` replaced; the test stops when it is not there.
inline std::string with(std::string text, std::string_view from, std::string_view to) {
    const std::size_t at = text.find(from);
    INFO("not in the text: " << from);
    REQUIRE(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

// A story with a choice: first -> fork -> (left -> good | right -> bad | bad), both maps small.
inline std::string two_ways() {
    const auto map = [](std::string_view id, std::string_view to) {
        return "{ \"id\": \"" + std::string{id} +
               R"(", "kind": "map", "title": "title", "galaxy": { "source": "generated", "seed": 8, "size": 0 },
"empires": [{ "id": "me", "control": "human" }, { "id": "other", "control": "computer" }],
"goals": [{ "id": "one", "need": "required", "points": 30, "when": { "is": "turn_reached", "turn": 5 } }],
"links": [{ "on": "won", "to": ")" +
               std::string{to} + "\" }] },\n";
    };
    const std::string fork =
        R"({ "id": "fork", "kind": "choice", "title": "title", "text": "title", "options": [
{ "id": "l", "text": "title", "to": "left" }, { "id": "r", "text": "title", "to": "right" }, { "id": "b", "text": "title", "to": "bad" }] },
)";
    std::string json =
        with(small_campaign(), "{ \"on\": \"won\", \"to\": \"good\" }", "{ \"on\": \"won\", \"to\": \"fork\" }");
    return with(std::move(json), "{ \"id\": \"good\"",
                fork + map("left", "good") + map("right", "bad") + "{ \"id\": \"good\"");
}

// The largest fleet that can wait for a later map, a thousand ships that are all different and other ones for each
// `map`: no campaign does that, but the file of its run gets too large with some eighty of them.
inline std::vector<sim::FleetShip> thousand_ships(int map) {
    std::vector<sim::FleetShip> out;
    for (int n = 0; n < campaign::kMostWaiting; ++n) {
        sim::FleetShip ship{
            .design = {.name = std::string(12, '\xF4') + std::to_string(n % 1000), .hull = 4, .picture = 32}};
        for (std::size_t w = 0; w < 8; ++w) {
            ship.design.weapons[w] = {.weapon = static_cast<std::uint8_t>(1 + (map + n) % 39),
                                      .count = static_cast<std::uint8_t>(1 + n % 99),
                                      .arc = 16,
                                      .mods = static_cast<std::uint16_t>((n * 31 + map * 7 + 1000) & 0x7FFF),
                                      .ammo = 20};
        }
        out.push_back(std::move(ship));
    }
    return out;
}

// Its texts, complete in English only.
inline std::string small_texts() {
    return R"({ "title": "Small", "first.title": "First", "good.title": "Good", "bad.title": "Bad", "hello": "We, {empire:rival}, saw {ruler} at {place:gate}." })";
}

inline campaign::PackageFiles small_files(std::string campaign = small_campaign()) {
    return {{{"campaign.json", std::move(campaign)}, {"text/en.json", small_texts()}}};
}

}  // namespace openmoo2::test
