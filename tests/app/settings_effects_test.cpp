// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The switches of the settings page in the running program (#259). Synthetic data.
#include "../../src/app/src/settings_effects.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>

#include "../../src/app/src/auto_turn.hpp"
#include "../save/synthetic_save.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/turn_note.hpp"

using namespace openmoo2;

namespace {

// A running program on the synthetic galaxy save.
struct Game {
    app::Options options;
    app::Session session;
};

void setup(Game& g, const std::string& name) {
    const auto data = test::make_galaxy_data(name);
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    parsed->header.colony_slot_high_water = 10;
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    for (save::Star& s : parsed->stars) {
        for (std::size_t e = 0; e < 8; ++e) {
            s.raw[save::kStarLastColonyOffset + e] = 0xFF;
        }
    }
    const auto file = data / "SAVE1.GAM";
    REQUIRE(save::write_original_save_file(file, *parsed).has_value());
    g.options.load = file.string();
    g.options.data_dir = data.string();
    auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = save::SidecarMode::classic;
}

}  // namespace

TEST_CASE("settings: the running game's map follows the switch for relocation lines", "[app][settings-switches]") {
    Game g;
    setup(g, "openmoo2-switch-lines");
    auto screen = app::open_galaxy_map(g.options, g.session);
    REQUIRE(screen.has_value());
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(screen->get());
    REQUIRE(map != nullptr);
    // The fixture's words are pseudo-random: a star's target counts only when it is a star of the game.
    for (std::size_t s = 0; s < map->view().stars.size(); ++s) {
        const auto& raw = g.session.save->stars[s].raw;
        const int word = raw[0x54] | (raw[0x55] << 8);
        const int target = map->view().stars[s].relocation_to;
        CHECK(target == (word < 36 ? word : 0xFFFF));
    }
}

TEST_CASE("settings: a box that comes back after an order does not grow again", "[app][settings-switches]") {
    Game g;
    setup(g, "openmoo2-switch-grow");
    REQUIRE(app::open_galaxy_map(g.options, g.session).has_value());
    const auto open = [&g] {
        return app::grow_open(g.session, {100, 100}, {180, 148, 347, 273},
                              ui::Transition::push(std::make_unique<ui::TurnNoteScreen>(nullptr, nullptr)), {});
    };
    g.session.options.expanding_help = false;
    CHECK(open().next->name() == "turn-note");
    g.session.options.expanding_help = true;
    CHECK(open().next->name() == "growing-box");
    CHECK(app::box_at_once(open()).next->name() == "turn-note");
    CHECK(app::box_at_once(ui::Transition::stay()).next == nullptr);
}

// The windows that the original opens for a star over the map (#809), and the repair (#818).
TEST_CASE("settings: a window of a star moves the zoomed map in Classic, and the repair leaves it",
          "[app][settings-switches]") {
    Game g;
    setup(g, "openmoo2-switch-star");
    REQUIRE(app::open_galaxy_map(g.options, g.session).has_value());
    app::Session& s = g.session;
    const auto block = save::read_galaxy_block(*s.save, "s.gam");
    REQUIRE(block.has_value());
    // One star in sight of the view at the corner, and one out of sight.
    auto changed = std::make_shared<save::SaveFile>(*s.save);
    changed->stars[1].x = 400;
    changed->stars[1].y = 300;
    changed->stars[2].x = static_cast<std::uint16_t>(block->galaxy_width - 1);
    changed->stars[2].y = static_cast<std::uint16_t>(block->galaxy_height - 1);
    s.save = changed;
    const ui::MapZoomView start{.scale = 10};
    const auto open = [&](int star) {
        s.map_zoom = start;
        auto window = app::open_at_star(s, star, {300, 200},
                                        ui::Transition::push(std::make_unique<ui::TurnNoteScreen>(nullptr, nullptr)));
        REQUIRE(window.next != nullptr);
        return std::string{window.next->name()};
    };
    s.options.expanding_help = false;
    CHECK(open(1) == "turn-note");
    CHECK(s.map_zoom.corner != start.corner);
    CHECK(open(2) == "turn-note");
    CHECK(s.map_zoom.corner == start.corner);  // out of sight, and without growing boxes: nothing moves
    CHECK(open(-1) == "turn-note");
    CHECK(s.map_zoom == start);
    s.options.expanding_help = true;
    CHECK(open(1) == "growing-box");
    CHECK(open(2) == "growing-box");
    CHECK(s.map_zoom.corner != start.corner);
    s.map_zoom = {};
    app::show_star_of_window(s, 1);
    CHECK(s.map_zoom == ui::MapZoomView{});  // the whole galaxy

    // The repair: the map stays, and a window without its star in sight opens at once.
    save::Sidecar rules;
    rules.options = {"fix.ui.map_stays"};
    s.sidecar = rules;
    CHECK(open(1) == "growing-box");
    CHECK(s.map_zoom == start);
    CHECK(open(2) == "turn-note");
    CHECK(s.map_zoom == start);
    s.sidecar.reset();
    // The Remake has its camera and never did so.
    s.game_mode = save::SidecarMode::modern;
    CHECK(open(1) == "turn-note");
    CHECK(s.map_zoom == start);
}

TEST_CASE("settings: a turn is quiet without a mark for the player and without strangers at his stars",
          "[app][settings-switches]") {
    Game g;
    setup(g, "openmoo2-switch-quiet");
    REQUIRE(app::open_galaxy_map(g.options, g.session).has_value());
    auto changed = std::make_shared<save::SaveFile>(*g.session.save);
    save::SaveFile& game = *changed;
    game.header.raw[save::kDifficultyOffset] = 2;  // the synthetic bytes are random
    g.session.save = changed;
    g.session.viewer = 0;
    game.tail[save::kInterestingOffset - save::kTailOffset] = 0;
    const auto turn = save::to_turn_state(game, "s.gam");
    INFO((turn ? std::string{"read"} : turn.error().message));
    REQUIRE(turn);
    sim::GalaxyView map;
    CHECK(app::quiet_turn(g.session, map));
    game.tail[save::kInterestingOffset - save::kTailOffset] = 1;
    CHECK_FALSE(app::quiet_turn(g.session, map));
    game.tail[save::kInterestingOffset - save::kTailOffset] = 0;

    sim::FleetSight fleet;
    fleet.owner = 1;
    fleet.members = {2};  // the third ship on the map: slot 3 of the save, as slot 1 is free
    map.fleets.push_back(fleet);
    for (std::size_t slot = 0; slot < 4; ++slot) {
        game.ships[slot].mode = slot == 1 ? 5 : 0;
    }
    game.ships[2].star_or_trip = 8;  // the slot with the map's number: a star without colonies
    game.stars[8].raw[0x38] = 0;
    game.ships[3].star_or_trip = 500 + 7;  // on its way to star 7
    game.stars[7].raw[0x38] = 0b10;        // a colony of the other empire only
    CHECK(app::quiet_turn(g.session, map));
    game.stars[7].raw[0x38] = 0b11;  // one of the player's, too
    CHECK_FALSE(app::quiet_turn(g.session, map));
    map.fleets[0].owner = 0;  // his own fleet
    CHECK(app::quiet_turn(g.session, map));
}

// The offer of a leader opens for the star of the planet that has the number of the capital's colony, and without a
// capitol for one of the empire's colonies by lot: both seen in the original on 2026-12-29 (#2277).
TEST_CASE("settings: the offer of a leader takes the number of a colony for a planet's, as the original (#2277)",
          "[app][settings-switches]") {
    constexpr std::size_t kCapitol = 0x13F;
    Game g;
    setup(g, "openmoo2-offer-star");
    REQUIRE(app::open_galaxy_map(g.options, g.session).has_value());
    app::Session& s = g.session;
    save::SaveFile game = *s.save;
    REQUIRE(game.planets.size() > 30);
    // Colonies 2, 5 and 9 of the viewer on other planets, each planet of another star.
    for (std::size_t p = 0; p < 31; ++p) {
        game.planets[p].star = static_cast<std::uint8_t>(p);
    }
    for (const std::size_t c : {2U, 5U, 9U}) {
        game.colonies[c].owner = static_cast<std::uint8_t>(s.viewer);
        game.colonies[c].planet = static_cast<std::uint16_t>(20 + c);
        game.colonies[c].raw[kCapitol] = c == 5 ? 1 : 0;
    }
    const auto star = [&] {
        s.save = std::make_shared<const save::SaveFile>(game);
        return app::star_of_leader_offer(s);
    };
    CHECK(star() == 5);

    // Without a capitol, five offers of the running original: the generator before the draws, the colonies of the
    // empire and the one whose number it took.
    struct Lot {
        std::uint32_t generator;
        std::size_t own;
        std::size_t taken;
    };
    for (save::Colony& c : game.colonies) {
        c.raw[kCapitol] = 0;
    }
    game.header.colony_slot_high_water = 21;
    game.colonies[30].owner = static_cast<std::uint8_t>(s.viewer);  // a leftover behind the count does not take part
    game.colonies[30].raw[kCapitol] = 1;
    for (const Lot& lot : {Lot{0x573771C3, 5, 3}, Lot{0xF1773EA0, 2, 1}, Lot{0x273F9D72, 5, 1}, Lot{0x539B97AF, 7, 1},
                           Lot{0x62C9135E, 4, 0}}) {
        CAPTURE(lot.generator);
        for (std::size_t c = 0; c < 21; ++c) {  // every third record from the second on is one of them
            const std::size_t place = c / 3;
            game.colonies[c].owner =
                c % 3 == 1 && place < lot.own ? static_cast<std::uint8_t>(s.viewer) : save::kColonyFreeOwner;
        }
        game.header.rng_seed = lot.generator;
        CHECK(star() == static_cast<int>(3 * lot.taken + 1));
        CHECK(s.save->header.rng_seed == lot.generator);  // the window itself draws nothing from the game
    }
    for (save::Colony& c : game.colonies) {
        c.owner = save::kColonyFreeOwner;
    }
    CHECK(star() == -1);
}
