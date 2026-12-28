// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#1567): the running program without its window shows a person the same from his copy of the game
// (save::copy_for) as from the whole game: every picture, pointer, sound and window of every screen, with the pointer
// and clicks all over them (same_view.hpp), for several people. And the secrets of secrets.hpp change no byte of his
// copy. Runs when MOO2_LBX_DIR and OPENMOO2_HOTSEAT_BATTLE_SAVE are set (seat_table.hpp).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/app/run_turns.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "same_view.hpp"
#include "same_view_places.hpp"
#include "secrets.hpp"

using namespace openmoo2;
using namespace seat_test;

namespace {

// The view options of the running game, as its map takes them.
sim::ViewOptions options_of(const app::Session& session) {
    auto options = session.sidecar ? sim::view_options_from(session.sidecar->options) : sim::ViewOptions{};
    options.orders_of_others_hidden = true;
    return options;
}

save::SaveFile copy_of(const save::SaveFile& game, sim::PlayerId person, const sim::ViewOptions& options,
                       std::span<const std::string> journal = {}) {
    auto copy = save::copy_for(game, person, options, journal);
    INFO((copy ? std::string{} : copy.error().message));
    REQUIRE(copy.has_value());
    return std::move(*copy);
}

// The human `person` sits at the map of the game after `edit`, with every window of the turn read.
std::unique_ptr<Table> at_map(const Given& given, std::uint16_t person, const Edit& edit) {
    auto table = given.open(given.made(edit));
    table->sit(person);
    for (int n = 0; n < 20 && table->shown() != "galaxy-map"; ++n) {
        same_view::press(*table, ui::Key::escape);
    }
    REQUIRE(table->shown() == "galaxy-map");
    return table;
}

// He looks at everything twice, each time in a program of its own: in the game and in his copy. `clicks`: also what
// opens from the screens, which takes minutes; without them the screens with the pointer all over them.
void compare(const Given& given, std::uint16_t person, const Edit& edit, bool clicks = false) {
    const auto whole = at_map(given, person, edit), guest = at_map(given, person, edit);
    const std::shared_ptr<const save::SaveFile> game = whole->session.save;
    auto his =
        std::make_shared<save::SaveFile>(copy_of(*game, person, options_of(whole->session), whole->session.journal));
    // The screens pick words and tunes with the luck, and the copy has another number for it: here the same one, so
    // that only the rest is compared.
    his->header.rng_seed = game->header.rng_seed;
    const std::shared_ptr<const save::SaveFile> copy = his;
    const auto own = secrets::colonies_of(*game, person);
    REQUIRE_FALSE(own.empty());
    for (same_view::Place& place :
         same_view::places(own.front(), static_cast<std::int16_t>(secrets::unknown_star(*game, 0)))) {
        if (!clicks) {
            place.clicked = {0, 0, 0, 0};
            place.hover = 2 * place.hover;
        }
        const auto seen = same_view::look_around(*whole, game, place);
        const std::string found = same_view::differences(seen, same_view::look_around(*guest, copy, place));
        INFO("place: " << place.name << ", " << found);
        CHECK(found.empty());
    }
}

// The report about a computer player would name its war with the stranger, so the humans have met none of them. And
// the stranger has no colony beside one of the first human, whose colony screen would name him.
void alone(save::SaveFile& g) {
    secrets::prepare(g);
    for (std::size_t e = 2; e < g.player_count; ++e) {
        for (const std::size_t human : {std::size_t{0}, std::size_t{1}}) {
            for (const std::size_t at : {secrets::kMet, secrets::kTreaty}) {
                g.players[human].raw[at + e] = g.players[e].raw[at + human] = 0;
            }
        }
    }
    for (const std::uint16_t c : secrets::colonies_of(g, secrets::kStranger)) {
        if (secrets::has(g.stars[secrets::star_of_colony(g, c)], secrets::kColonized, 0)) {
            g.planets[g.colonies[c].planet].colony = 0xFFFF;
            g.colonies[c].owner = save::kColonyFreeOwner;
        }
    }
}

}  // namespace

// A test of its own, so that the comparison can run it beside the others: it takes longer than all of them (#472).
TEST_CASE("player copy: every screen and click of a person looks the same from his copy", "[app][hotseat][data]") {
    const Given given;
    compare(given, 0, secrets::prepare, true);
}

TEST_CASE("player copy: every screen of a person looks the same from his copy", "[app][hotseat][data]") {
    const Given given;
    SECTION("the second human") {
        compare(given, 1, secrets::prepare);
    }
    SECTION("an officer who knows the galaxy") {
        compare(given, 0, secrets::prepare_for_one_who_knows);
    }
    SECTION("a race that sees everything") {
        compare(given, 0, [](save::SaveFile& g) {
            secrets::prepare(g);
            g.players[0].raw[secrets::kSeesAll] = 1;
        });
    }
    SECTION("allies") {
        compare(given, 0, [](save::SaveFile& g) {
            secrets::prepare(g);
            g.players[0].raw[secrets::kTreaty + 1] = g.players[1].raw[secrets::kTreaty] = 2;
        });
    }
}

TEST_CASE("player copy: a secret of the others changes no byte of it", "[app][hotseat][data]") {
    const Given given;
    const auto check = [&](const Edit& prepare, const std::vector<secrets::Secret>& all) {
        auto game = save::read_save_file(content::from_utf8(given.save));
        REQUIRE(game.has_value());
        prepare(*game);
        const sim::ViewOptions options{.cloaked_ships_stay_hidden = true,
                                       .count_seen_ships = true,
                                       .orders_of_others_hidden = true,
                                       .unmet_hidden = true};
        const auto bytes = save::serialize_save(copy_of(*game, 0, options));
        REQUIRE(bytes.has_value());
        CHECK_FALSE(all.empty());
        for (const secrets::Secret& secret : all) {
            save::SaveFile other = *game;
            secret.change(other);
            const auto after = save::serialize_save(copy_of(other, 0, options, secrets::journal_of(secret, *game)));
            REQUIRE(after.has_value());
            const auto [here, there] = std::ranges::mismatch(*bytes, *after);
            const bool same = here == bytes->end() && there == after->end();
            INFO("secret: " << secret.name << ", first difference at byte " << here - bytes->begin());
            CHECK(same);
        }
    };
    check(alone, secrets::of_the_others(given.rules));
    check(secrets::prepare_for_one_who_knows, secrets::of_monsters());
}
