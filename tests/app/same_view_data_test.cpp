// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#1470): what one person must not know about the others is nowhere to be seen, in the Remake and with
// several people at one computer. Two games that differ only in the secret are looked at with the pointer and clicks
// all over every screen (same_view.hpp, same_view_places.hpp). Covered: the map with the boxes of the stars and fleets,
// colonies, planets, fleets, its relocation, leaders, races, reports, the audience and its demands, research, ship
// design, the five pages of INFO, the search, the notes, the message log and an own colony. Runs when MOO2_LBX_DIR
// names the data folder and OPENMOO2_HOTSEAT_BATTLE_SAVE the save of seat_table.hpp.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include "same_view_places.hpp"
#include "secrets.hpp"

using namespace openmoo2;
using namespace seat_test;
using same_view::Place;
using secrets::Secret;

namespace {

// Human 0 looks at both games, every place.
void compare(const Given& given, const Edit& base, const std::vector<Secret>& changes) {
    const auto open = [&](const Edit& change) {
        auto t = given.open(given.made([&](save::SaveFile& g) {
            base(g);
            if (change) {
                change(g);
            }
        }));
        t->sit(0);
        for (int n = 0; n < 20 && t->shown() != "galaxy-map"; ++n) {
            same_view::press(*t, ui::Key::escape);
        }
        REQUIRE(t->shown() == "galaxy-map");
        return t;
    };
    auto first = open({});
    const auto first_game = first->session.save;
    const auto own = secrets::colonies_of(*first_game, 0);
    REQUIRE_FALSE(own.empty());
    const std::vector<Place> all =
        same_view::places(own.front(), static_cast<std::int16_t>(secrets::unknown_star(*first_game, 0)));
    std::vector<std::vector<same_view::Seen>> seen;
    for (const Place& place : all) {
        const auto start = std::chrono::steady_clock::now();
        seen.push_back(same_view::look_around(*first, first_game, place));
        INFO(place.name << ": " << seen.back().size() << " looks, "
                        << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << " s");
        CHECK(seen.back().size() > 1);  // else it did not open, and nothing would be compared
    }
    first.reset();
    // The places at which the game with these changes looks different.
    const auto told = [&](const std::string& name, const Edit& change, const std::vector<std::size_t>& where) {
        std::vector<std::size_t> out;
        auto second = open(change);
        const auto game = second->session.save;
        // Every place, in the same order: the clocks of the moving pictures go on from one to the next.
        for (std::size_t k = 0; k < all.size(); ++k) {
            const auto now = same_view::look_around(*second, game, all[k]);
            if (std::ranges::find(where, k) == where.end()) {
                continue;
            }
            const std::string found = same_view::differences(seen[k], now);
            INFO("secret: " << name << ", place: " << all[k].name << ", " << found);
            CHECK(found.empty());
            if (!found.empty()) {
                out.push_back(k);
            }
        }
        return out;
    };
    std::vector<std::size_t> everywhere(all.size());
    std::iota(everywhere.begin(), everywhere.end(), std::size_t{0});
    // All secrets at once, but for those with spared places; only what is told then is looked for one by one.
    std::vector<Secret> together;
    for (const Secret& secret : changes) {
        if (secret.spared.empty()) {
            together.push_back(secret);
            continue;
        }
        std::vector<std::size_t> where;
        std::ranges::copy_if(everywhere, std::back_inserter(where), [&](std::size_t k) {
            return std::ranges::find(secret.spared, all[k].name) == secret.spared.end();
        });
        (void)told(secret.name, secret.change, where);
    }
    const auto places_told = told(
        "all together",
        [&together](save::SaveFile& g) {
            for (const Secret& secret : together) {
                secret.change(g);
            }
        },
        everywhere);
    if (!places_told.empty()) {
        (void)told("nothing (the comparison itself)", {}, places_told);
        for (const Secret& secret : together) {
            (void)told(secret.name, secret.change, places_told);
        }
    }
}

}  // namespace

TEST_CASE("same view: nothing a person sees tells the orders and secrets of the others", "[app][hotseat][data]") {
    const Given given;
    compare(given, secrets::prepare, secrets::of_the_others(given.rules));
}

TEST_CASE("same view: a monster the player does not see is not told, also to who knows the galaxy",
          "[app][hotseat][data]") {
    const Given given;
    compare(given, secrets::prepare_for_one_who_knows, secrets::of_monsters());
}
