// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A saved game with a colony that no order reached any more (#1180): its bought item had left the build list with the
// building it needed, the production that was paid for was still there. Loaded, it takes orders and waiting build lists
// at once. Hand-made game without data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

#include "../../src/app/src/build_screen_parts.hpp"
#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/build_time.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/settings_screen.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kFactory = 7;
constexpr int kPaid = 375;

// Empire 0 with one colony that builds nothing and has `kPaid` production waiting.
sim::TurnState stuck_colony(int factory_technology) {
    sim::TurnState s;
    for (int c = 0; c < sim::kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    for (int l = 0; l < sim::kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, 0xFF);
    }
    s.num_players = 2;
    s.num_colonies = 1;
    s.num_ships = 0;
    s.num_stars = 1;
    s.num_planets = 1;
    s.stardate = 35120;
    s.players.w8(0, 0x28, 100);
    s.players.w8(1, 0x28, 1);
    s.players.w8(0, 0x117 + factory_technology, 3);
    for (int k = 0; k < 5; ++k) {
        s.stars.w16(0, 0x4A + 2 * k, k == 0 ? 0 : 0xFFFF);
    }
    s.planets.w16(0, 0, 0);
    s.planets.w8(0, 4, 3);
    s.planets.w8(0, 5, 2);
    s.planets.w8(0, 6, 1);
    s.planets.w8(0, 8, 8);
    s.colonies.w8(0, 0, 0);
    s.colonies.w16(0, 2, 0);
    s.colonies.w8(0, 0x0A, 2);
    s.colonies.w32(0, 0x0C, 0x200);
    s.colonies.w32(0, 0x10, 0x200);
    for (int k = 0; k < sim::kQueueSlots; ++k) {
        s.colonies.w16(0, 0x115 + 2 * k, 0xFFFF);
    }
    s.colonies.w16(0, 0x12C, kPaid);
    return s;
}

// The game written to the bytes of a save and read back, in a session of the Remake with the rule that locks.
app::Session loaded_game() {
    app::Session s;
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    s.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    s.game_mode = save::SidecarMode::modern;
    s.sidecar = save::Sidecar{};
    s.sidecar->mode = save::SidecarMode::modern;
    s.sidecar->options = {"fix.colony.bought_item_locked"};
    s.comforts.build_lists = true;
    save::Bytes bytes = test::synthetic_galaxy_save_bytes();
    bytes[save::kDifficultyOffset] = 2;
    bytes[0x25B] = 1;  // the number of colony slots in use
    bytes[0x25C] = 0;
    for (std::size_t c = 0; c < save::kColonySlots; ++c) {  // random owners would be refused
        bytes[save::kColonyOffset + c * save::kColonySize] = save::kColonyFreeOwner;
    }
    auto game = save::parse_save(bytes, "s.gam");
    REQUIRE(game.has_value());
    const auto refused =
        save::apply_turn_state(*game, stuck_colony(play_rules(s)->ai.building_tech[kFactory]), "s.gam");
    INFO((refused ? refused->message : std::string{}));
    REQUIRE_FALSE(refused.has_value());
    const auto written = save::serialize_save(*game);
    REQUIRE(written.has_value());
    auto read = save::parse_save(*written, "stuck.gam");
    REQUIRE(read.has_value());
    s.save = std::make_shared<const save::SaveFile>(std::move(*read));
    s.viewer = 0;
    return s;
}

std::int16_t first_item(const app::Session& s) {
    return s.save->colonies[0].queue[0];
}

int paid(const app::Session& s) {
    const auto& raw = s.save->colonies[0].raw;
    return raw[0x12C] | (raw[0x12D] << 8);
}

}  // namespace

TEST_CASE("bought item gone: a colony that stood still takes the first order after loading", "[app][build-lists]") {
    app::Session s = loaded_game();
    REQUIRE(first_item(s) == sim::kQueueEmpty);
    REQUIRE(paid(s) == kPaid);
    sim::SetBuildQueue order{.colony = 0, .items = {}, .autobuild = false};
    order.items.fill(sim::kQueueEmpty);
    order.items[0] = sim::kQueueTradeGoods;  // what leaving the colony screen puts into an empty list
    const auto r = app::issue_command(s, {.player = 0, .order = order});
    INFO(r.message);
    CHECK(r.ok());
    CHECK(first_item(s) == sim::kQueueTradeGoods);
    order.items[0] = kFactory;
    CHECK(app::issue_command(s, {.player = 0, .order = order}).ok());
    CHECK(first_item(s) == kFactory);
    CHECK(paid(s) == kPaid);  // it goes to the factory at the end of the turn
}

TEST_CASE("bought item gone: what waits for such a colony comes in at the start of the turn", "[app][build-lists]") {
    app::Session s = loaded_game();
    s.build_waits = {{.empire = 0, .colony = 0, .items = {kFactory, kListTradeGoods}}};
    app::bring_in_waiting(s);
    CHECK(first_item(s) == kFactory);
    CHECK(s.save->colonies[0].queue[1] == sim::kQueueTradeGoods);
    CHECK(s.build_waits.empty());
}

// The mark of the overlay "production" asked without the rules of the game and said 1 turn (#1388).
TEST_CASE("bought item gone: the map says as many turns for the next item as the colonies list", "[app][overlays]") {
    for (const bool rule : {true, false}) {
        CAPTURE(rule);
        app::Session s = loaded_game();
        if (!rule) {
            s.sidecar->options.clear();
        }
        auto changed = std::make_shared<save::SaveFile>(*s.save);
        save::Colony& colony = changed->colonies[0];
        colony.queue[0] = kFactory;
        for (const auto& [at, value] : {std::pair{0x115, kFactory}, {0x116, 0}, {0x12C, 5}, {0x12D, 0}, {0xE9, 6}}) {
            colony.raw[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(value);  // 5 left over, 6 industry
        }
        s.save = changed;
        const auto list =
            save::to_colonies_list_view(*s.save, 0, play_rules(s)->economy, "stuck.gam", app::session_view_options(s));
        REQUIRE(list.has_value());
        REQUIRE(list->rows.size() == 1);
        CHECK((list->rows[0].turns > 1) == rule);

        auto view = app::session_galaxy_view(s);
        REQUIRE(view.has_value());
        ui::ScreenStack stack;
        auto map = std::make_unique<ui::GalaxyMapScreen>(std::move(*view), ui::MapViewport::whole_galaxy(15, 1),
                                                         std::shared_ptr<const ui::GalaxyMapArt>{});
        const ui::GalaxyMapScreen& shown = *map;
        stack.push(std::move(map));
        ComfortSettings settings;
        settings.overlays.production = true;
        const app::Options options;
        app::Comforts comforts(options, s, stack, settings);
        if (rule) {  // switched on a moment ago, and the page of the settings is still open over the map (#1586)
            stack.push(std::make_unique<ui::SettingsScreen>(std::shared_ptr<const ui::MetalArt>{}, settings,
                                                            ui::SettingsHandler{}, ui::SettingsList{}));
        }
        comforts.tick();
        REQUIRE_FALSE(shown.star_colonies().empty());
        CHECK(shown.star_colonies()[0].turns == list->rows[0].turns);
    }
}

// Building 8 bought at the price it has beside building 40, which is sold afterwards: it stays bought and locked, and
// costs 400 more again. 1.31 says 1 turn for it on every screen; with the rule they say what the turn keeps (#2022).
TEST_CASE("bought item gone: a building bought cheaper than it costs now says its true turns (#2022)",
          "[app][build-lists]") {
    constexpr int kUpgrade = 8, kOlder = 40, kBuildings = 0x136;
    for (const bool rule : {true, false}) {
        app::Session s = loaded_game();
        if (!rule) {
            s.sidecar->options.clear();
        }
        const auto rules = play_rules(s);
        const int cost = rules->economy.building_cost[kUpgrade];
        const int stored = cost - 400;
        REQUIRE(stored > 0);
        // Net industry and the turns: nothing, one short of the lost discount, just the discount, a quarter of it.
        for (const int industry : {0, 399, 400, 100}) {
            CAPTURE(rule, industry);
            auto changed = std::make_shared<save::SaveFile>(*s.save);
            save::Colony& colony = changed->colonies[0];
            colony.queue[0] = kUpgrade;
            const auto word = [&colony](std::size_t at, int value) {
                colony.raw[at] = static_cast<std::uint8_t>(value & 0xFF);
                colony.raw[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
            };
            word(0x115, kUpgrade);
            word(0xE9, industry);
            word(0x125, 0);
            word(0x12C, stored);
            colony.raw[0xF0] = 0;
            colony.raw[kBuildings + kOlder] = 0;
            s.save = changed;
            const int told = rule ? sim::turns_to_build(cost, stored, industry) : 1;
            // The Remake keeps a mark of its own for "never" in the views (#2205).
            const auto shown = [](int turns) { return turns == sim::kStalledTurns ? int{sim::kNoTurns} : turns; };
            const auto options = app::session_view_options(s);
            const auto list = save::to_colonies_list_view(*s.save, 0, rules->economy, "stuck.gam", options);
            REQUIRE(list.has_value());
            REQUIRE(list->rows.size() == 1);
            CHECK(shown(list->rows[0].turns) == told);
            CHECK(list->rows[0].bought);
            const auto panel = save::to_colony_panel_view(*s.save, rules->economy, 0, 0, "stuck.gam", options);
            REQUIRE(panel.has_value());
            CHECK(shown(panel->head.turns) == told);
            CHECK(panel->head.bought);
            CHECK_FALSE(panel->buyable);
            CHECK((panel->head.progress >= panel->head.cost) == !rule);  // what the bar shows
            const auto view = app::read_build_view(s, 0);
            REQUIRE(view.has_value());
            CHECK(ui::shown_turns_left(*view, cost) == told);
        }
    }
}

// A turn that was given up builds the map anew over the same game. The new map often lies where the old one was, and
// counted as marked then (#1667).
TEST_CASE("bought item gone: every new map of the same game gets the marks of the colonies", "[app][overlays]") {
    app::Session s = loaded_game();
    const auto view = app::session_galaxy_view(s);
    REQUIRE(view.has_value());
    const auto new_map = [&view] {
        return std::make_unique<ui::GalaxyMapScreen>(*view, ui::MapViewport::whole_galaxy(15, 1),
                                                     std::shared_ptr<const ui::GalaxyMapArt>{});
    };
    ui::ScreenStack stack;
    stack.push(new_map());  // stays below, so that the stack does not end
    stack.push(new_map());
    ComfortSettings settings;
    settings.overlays.production = true;
    const app::Options options;
    app::Comforts comforts(options, s, stack, settings);
    int without = 0;
    for (int k = 0; k < 20; ++k) {
        comforts.tick();
        const auto& map = dynamic_cast<const ui::GalaxyMapScreen&>(*stack.top());
        without += map.star_colonies().empty() ? 1 : 0;
        stack.request(ui::Transition::pop());
        stack.request(ui::Transition::push(new_map()));
    }
    CHECK(without == 0);
}

// Here for its hand-made game with a colony of its own: with that colony busy there is none to go to.
TEST_CASE("app: with every colony busy the next-colony action only clicks quietly, in Classic nothing (#1895)",
          "[app][comforts]") {
    const auto action = std::ranges::find(kKeyActions, "next_colony", &KeyAction::id);
    REQUIRE(action != kKeyActions.end());
    const KeyChord chord = action->keys[0];
    ui::InputEvent pressed;
    pressed.type = ui::InputEvent::Type::key_down;
    pressed.key = chord.kind == KeyChord::Kind::tab ? ui::Key::tab : ui::Key::character;
    pressed.character = chord.code;
    pressed.shift = chord.shift;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        app::Session s = loaded_game();
        s.program_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        auto busy = std::make_shared<save::SaveFile>(*s.save);
        busy->colonies[0].queue[0] = kFactory;
        busy->colonies[0].raw[0x115] = kFactory;
        busy->colonies[0].raw[0x116] = 0;
        s.save = busy;
        const auto view = app::session_galaxy_view(s);
        REQUIRE(view.has_value());
        ui::ScreenStack stack;
        stack.push(std::make_unique<ui::GalaxyMapScreen>(*view, ui::MapViewport::whole_galaxy(15, 1),
                                                         std::shared_ptr<const ui::GalaxyMapArt>{}));
        ComfortSettings stored;
        stored.comforts = ComfortFeatures{};
        const ComfortSettings settings = effective_comfort_settings(stored, classic);
        const app::Options options;
        app::Comforts comforts(options, s, stack, settings);
        CHECK(comforts.key(pressed) == !classic);
        CHECK(stack.size() == 1);
        CHECK(comforts.layer().shown_message().empty());
        const std::vector<audio::EffectOrder> clicked{{audio::Effect::click}};
        CHECK(s.pending_effects == (classic ? std::vector<audio::EffectOrder>{} : clicked));
    }
}
