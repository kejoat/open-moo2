// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#2052): a turn with a battle by hand, played with keys alone on the screens of the program: from the map
// over the question what to attack to the end of the battle and the next turn. Runs when MOO2_LBX_DIR names the data
// folder and OPENMOO2_BATTLE_SAVE_CASES the cases of battle_save_data_test.cpp; the first one has two people at one
// computer who fight each other, so both sides go by keys.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/battle_light.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;
using ui::Key;
using What = ui::BattleAim::What;

namespace {

// The keys of the players on the program's screens; every key goes the way of the program's own.
struct Keys {
    test::Game& game;
    app::Comforts& comforts;
    std::map<std::string, int> met{};

    void press(Key k, char c = 0) {
        ui::InputEvent e;
        e.key = k;
        e.character = c;
        if (!comforts.key(e)) {
            game.stack.handle(e);
        }
    }
    void letter(char c) { press(Key::character, c); }
    void look() { game.run(ui::kMarkRestTicks + 1); }
    void enter() {
        look();
        press(Key::enter);
    }
    [[nodiscard]] ui::TacticalScreen* battle() { return dynamic_cast<ui::TacticalScreen*>(game.stack.top()); }
    // Until a ship waits for its orders again.
    void settle() {
        for (int n = 0; n < 20000 && battle() != nullptr && !battle()->waiting() && !battle()->ended(); ++n) {
            game.run(1);
            if (battle() != nullptr && battle()->box_waiting()) {
                enter();
            }
        }
    }
    // Fires at the nearest enemy when a weapon reaches it.
    bool fire() {
        look();
        press(Key::page_down);
        CHECK(battle()->light_aim().what == What::ship);
        const std::string words = battle()->light_words();
        if (words.find("fire") != 0 && words.find("feuern") != 0) {
            return false;
        }
        enter();
        settle();
        ++met["volleys"];
        return true;
    }
    // Towards that enemy, as far as the ship comes.
    void fly() {
        const render::Point foe = battle()->light().cell;
        press(Key::home);
        const bool right = foe.x > battle()->light().cell.x;
        bool can = false;
        for (int k = 0; k < 14 && std::abs(foe.x - battle()->light().cell.x) > 3; ++k) {
            press(right ? Key::right : Key::left);
            if (battle()->light_aim().what != What::move) {
                press(right ? Key::left : Key::right);
                break;
            }
            can = true;
        }
        if (can && battle()->light_aim().what == What::move) {
            enter();
            settle();
            ++met["flights"];
        }
    }
    // One ship: fires, or flies and fires then; its turn ends with D.
    void ship() {
        const sim::TacticalState& s = battle()->run()->state;
        const std::pair now{s.current, s.round};
        const auto still = [&] {
            return battle() != nullptr && battle()->waiting() && std::pair{s.current, s.round} == now;
        };
        if (!fire()) {
            fly();
            if (still()) {
                fire();
            }
        }
        if (still()) {
            look();
            letter('d');
            settle();
        }
    }
};

}  // namespace

TEST_CASE("play by keys: a battle by hand from the question before it to the next turn (needs MOO2_LBX_DIR)",
          "[app][tactical][mark][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_BATTLE_SAVE_CASES");
    if (data.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_BATTLE_SAVE_CASES is not set");
    }
    auto loaded = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    const auto cases = test::read_cases(content::from_utf8(file));
    REQUIRE_FALSE(cases.empty());
    const auto folder = test::unique_root("openmoo2-battle-by-keys");
    std::filesystem::create_directories(folder);
    auto game = test::open(cases.front().save, data, save::SidecarMode::modern, rules, folder);
    const auto before = game->session.save->header.stardate_x10;
    game->until = before + 1;
    const ComfortSettings settings;
    app::Comforts comforts(game->options, game->session, game->stack, settings);
    Keys keys{*game, comforts};
    std::string way;
    std::string last;
    for (int n = 0; n < 4000 && game->session.save->header.stardate_x10 == before; ++n) {
        game->run(60);
        const std::string shown = game->shown();
        if (shown != last) {
            way += " " + shown;
            ++keys.met[shown];
        }
        last = shown;
        if (shown == "tactical") {
            keys.settle();
            if (keys.battle() != nullptr && keys.battle()->waiting()) {
                keys.ship();
            }
        } else if (shown == "galaxy-map") {
            keys.letter('t');
        } else if (shown != "turn-battles") {  // what waits for a choice shows its light first
            const bool places = !game->stack.top()->mark_fields().places.empty();
            keys.press(places && !game->stack.marked_place() ? Key::down : Key::enter);
        }
    }
    INFO("the way:" << way);
    CHECK(game->session.save->header.stardate_x10 == before + 1);
    CHECK(keys.met["battle-target"] >= 1);
    CHECK(keys.met["tactical"] >= 1);
    CHECK(keys.met["volleys"] > 0);
    WARN("by keys:" << way << "; " << keys.met["flights"] << " flights, " << keys.met["volleys"] << " volleys");
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
}
