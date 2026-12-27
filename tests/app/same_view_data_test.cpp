// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#1470): what one person must not know about the others is nowhere to be seen, in the Remake and with
// several people at one computer. Two games that differ only in the secret are looked at with the pointer and clicks
// all over every screen (same_view.hpp, same_view_places.hpp). The short comparison looks at the places that showed a
// leak once and runs with every reference suite; the whole one looks at all and is for the slow runs of the suite
// (docs/tools/reference-suite.md). Runs when MOO2_LBX_DIR names the data folder and OPENMOO2_HOTSEAT_BATTLE_SAVE the
// save of seat_table.hpp.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "same_view_places.hpp"
#include "secrets.hpp"

using namespace openmoo2;
using namespace seat_test;
using same_view::Place;
using secrets::Secret;

namespace {

enum class Rules : std::uint8_t { original, remake };  // those of 1.31, or what the Remake switches on by itself

// Human 0 sits at the computer in the game after `change`.
std::unique_ptr<Table> open(const Given& given, Rules rules, const Edit& base, const std::vector<Secret>& changes) {
    std::vector<std::string> notes;
    auto t = given.open(given.made([&](save::SaveFile& g) {
        base(g);
        for (const Secret& secret : changes) {
            secret.change(g);
        }
        notes = save::before_orders_lines(g);
    }));
    REQUIRE(t->session.sidecar.has_value());
    if (rules == Rules::remake) {
        t->session.sidecar->options =
            sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
        REQUIRE_FALSE(t->session.sidecar->options.empty());
    } else {
        // The original names an unknown star in the planets list; this fault has a switch of its own (#1483).
        t->session.sidecar->options = {"fix.ui.unexplored_star_name"};
    }
    for (const Secret& secret : changes) {
        std::ranges::move(secrets::journal_of(secret, *t->session.save), std::back_inserter(t->session.journal));
    }
    // The file was one of the original: what a load of the Remake's own reads out of it comes now.
    auto loaded = std::make_shared<save::SaveFile>(*t->session.save);
    save::read_before_orders(*loaded, notes);
    t->session.save = std::move(loaded);
    t->sit(0);
    for (int n = 0; n < 20 && t->shown() != "galaxy-map"; ++n) {
        same_view::press(*t, ui::Key::escape);
    }
    REQUIRE(t->shown() == "galaxy-map");
    return t;
}

// Human 0 looks at both games. Every place gets a program of its own, so nothing of one is left at the next.
void compare(Rules rules, const Edit& base, const std::vector<Secret>& changes, bool all_places) {
    const Given given;
    const auto look = [&](const Place& place, const std::vector<Secret>& with) {
        auto t = open(given, rules, base, with);
        const auto game = t->session.save;
        return same_view::look_around(*t, game, place);
    };
    std::vector<Place> places;
    {
        const auto first = open(given, rules, base, {});
        const auto own = secrets::colonies_of(*first->session.save, 0);
        REQUIRE_FALSE(own.empty());
        const auto unknown = static_cast<std::int16_t>(secrets::unknown_star(*first->session.save, 0));
        places = same_view::places(own.front(), unknown);
    }
    std::erase_if(places, [all_places](const Place& p) { return !all_places && !p.in_short; });
    REQUIRE_FALSE(places.empty());
    for (const Place& place : places) {
        std::vector<Secret> kept;
        std::ranges::copy_if(changes, std::back_inserter(kept), [&place](const Secret& s) {
            return std::ranges::find(s.spared, place.name) == s.spared.end();
        });
        const auto plain = look(place, {});
        INFO(place.name);
        CHECK(plain.size() > 1);  // else it did not open, and nothing would be compared
        const std::string found = same_view::differences(plain, look(place, kept));
        if (found.empty()) {
            continue;
        }
        // Which of them it is. Told at once, too: a run that is stopped for its time has no report
        // (reference_suite.py).
        std::string which;
        for (const Secret& secret : kept) {
            if (!same_view::differences(plain, look(place, {secret})).empty()) {
                which += (which.empty() ? "" : ", ") + secret.name;
            }
        }
        const std::string told =
            "place: " + place.name + ", secret: " + (which.empty() ? "only together" : which) + ", " + found;
        std::cerr << told << std::endl;
        FAIL_CHECK(told);
    }
}

// The secrets with the program's rule tables, which the orders need.
std::vector<Secret> of_the_others() {
    auto read = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(read.has_value());
    return secrets::of_the_others(std::make_shared<const content::GameRules>(std::move(*read)));
}

}  // namespace

TEST_CASE("same view in short: the places that told a secret once tell none", "[app][hotseat][data]") {
    compare(Rules::original, secrets::prepare, of_the_others(), false);
}

TEST_CASE("same view in short: a monster the player does not see is not told with the rules of 1.31",
          "[app][hotseat][data]") {
    compare(Rules::original, secrets::prepare_for_one_who_knows, secrets::of_monsters(), false);
}

TEST_CASE("same view everywhere: nothing a person sees tells the orders and secrets of the others",
          "[.slow][hotseat][data]") {
    compare(Rules::original, secrets::prepare, of_the_others(), true);
}

TEST_CASE("same view everywhere: the same with the rules the Remake switches on", "[.slow][hotseat][data]") {
    compare(Rules::remake, secrets::prepare, of_the_others(), true);
}

// With fix.ui.unseen_guard, which the Remake switches on, who knows the galaxy is told of the guard on purpose.
TEST_CASE("same view everywhere: a monster the player does not see is not told with the rules of 1.31",
          "[.slow][hotseat][data]") {
    compare(Rules::original, secrets::prepare_for_one_who_knows, secrets::of_monsters(), true);
}
