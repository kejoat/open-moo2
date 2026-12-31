// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tutorial that comes with the program, played by its own guide with the player's data (#532): from the screens of
// a new game to both endings, what reacts meanwhile, and that nothing is ever written. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/campaign_guide.hpp"
#include "openmoo2/app/tutorial_offer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "tutorial_play.hpp"

using namespace openmoo2;
using namespace openmoo2::test::tutorial;
namespace fs = std::filesystem;

TEST_CASE("tutorial: the guide plays it to both endings and leaves no trace (needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const int choice : {0, 1}) {
        INFO("way " << choice);
        const fs::path root = test::unique_root("tutorial-play");
        fs::create_directories(root / "saves");
        std::vector<std::vector<std::uint8_t>> ends;
        for (int again = 0; again < 2; ++again) {
            Play play(dir, root, choice, 40);
            play.session.language = choice == 0 ? Language::english : Language::german;  // each once
            std::string crowded;
            std::shared_ptr<const save::SaveFile> last;
            std::uint32_t turns = 0;
            bool won = false;
            while (!play.over() && play.ticks < kMostTicks) {
                play.step();
                if (play.guide->layer().crowded()) {
                    crowded +=
                        std::to_string(play.guide->step() + 1) + " " + std::string{play.stack.top()->name()} + "; ";
                }
                if (!play.guide->running() && play.stack.top()->name() == "titled-box") {
                    ui::InputEvent enter;  // the last box is the player's
                    enter.type = ui::InputEvent::Type::key_down;
                    enter.key = ui::Key::enter;
                    play.stack.next_key_counts();  // no player: the test does not wait
                    play.stack.handle(enter);
                }
                if (play.session.campaign && play.session.in_game) {
                    last = play.session.save;
                    turns = last->header.stardate_x10 - 35000U;
                    won = won || play.session.campaign->state.result == "won";
                }
            }
            INFO("stopped at '" << play.stack.top()->name() << "', step " << play.guide->step() + 1 << ", turn "
                                << turns);
            REQUIRE(play.over());
            INFO("no room for the box at step, screen: " << crowded.substr(0, 400));
            CHECK(crowded.empty());  // the words are short enough: the box covers nothing it speaks of
            CHECK(won);
            CHECK(turns == 8);
            REQUIRE(last);
            // Invaded, the planet is the player's; bombed, nobody lives there any more.
            const auto state = save::to_turn_state(*last, "end");
            REQUIRE(state.has_value());
            constexpr int kTarget = 10;
            CHECK(sim::owns_star(*state, 0, kTarget) == (choice == 0));
            CHECK_FALSE(sim::owns_star(*state, 1, kTarget));
            auto bytes = save::serialize_save(*last, "end");
            REQUIRE(bytes.has_value());
            ends.emplace_back(bytes->begin(), bytes->end());
        }
        CHECK(ends[0] == ends[1]);
        CHECK(fs::is_empty(root / "saves"));
    }
}

TEST_CASE("tutorial: YES at the question of the first start opens it, NO leaves the menu (needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool yes : {true, false}) {
        for (const bool german : {false, true}) {
            CAPTURE(yes, german);
            const fs::path root = test::unique_root("tutorial-offer");
            Play play(dir, root, 0, 0);
            play.options.campaign_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns");
            play.session.language = german ? Language::german : Language::english;
            // The words follow, as when the program changes its language: else the menu loads its pictures anew at
            // every drawing (#2295).
            ui::set_access_look(ui::access_look(), play.session.language);
            play.session.campaign_start.reset();
            auto menu = app::open_main_menu(play.options, play.session);
            REQUIRE(menu.has_value());
            play.stack.request(ui::Transition::restart(std::move(*menu)));
            std::optional<bool> answer;
            app::TutorialOffer offer(play.session, play.stack, true, [&](bool said) {
                answer = said;
                if (said) {
                    play.stack.request(app::open_tutorial(play.options, play.session));
                }
            });
            const auto go = [&](int ticks) {
                for (int i = 0; i < ticks; ++i) {
                    play.stack.tick();
                    offer.tick();
                    play.stack.draw(play.surface);
                    offer.draw(play.surface);
                }
            };
            go(400);  // the menu has moved in
            REQUIRE(play.stack.top()->name() == "main-menu");
            REQUIRE(offer.layer().shown());
            CHECK_FALSE(offer.layer().crowded());
            const render::Rect button = offer.layer().layout().value().buttons.at(yes ? 0 : 1);
            const render::Point at{button.x + button.w / 2, button.y + button.h / 2};
            // A press that the window forgets, by another size of the picture, answers nothing (#1920).
            CHECK(offer.mouse(mouse(ui::InputEvent::Type::mouse_down, at)));
            play.stack.set_canvas({854, 480}, {});
            go(2);
            const render::Rect moved = offer.layer().layout().value().buttons.at(yes ? 0 : 1);
            (void)offer.mouse(mouse(ui::InputEvent::Type::mouse_up, {moved.x + moved.w / 2, moved.y + moved.h / 2}));
            CHECK_FALSE(answer);
            play.stack.set_canvas({640, 480}, {});
            go(100);  // no double click of the press before
            CHECK(offer.mouse(mouse(ui::InputEvent::Type::mouse_down, at)));
            CHECK(offer.mouse(mouse(ui::InputEvent::Type::mouse_up, at)));
            CHECK(answer == yes);
            go(100);
            CHECK_FALSE(offer.layer().shown());
            CHECK(play.stack.top()->name() == (yes ? "new-game-options" : "main-menu"));
            CHECK((play.session.campaign_start != nullptr) == yes);
            play.guide->tick();
            CHECK(play.guide->running() == yes);
        }
    }
}

// Whoever skips the start presses Escape or Enter once more than needed; the question came by itself just then (#2609).
TEST_CASE("tutorial: no key answers the question of the first start before it can be read (needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const ui::Key pressed : {ui::Key::escape, ui::Key::enter}) {
        CAPTURE(static_cast<int>(pressed));
        const fs::path root = test::unique_root("tutorial-early-key");
        Play play(dir, root, 0, 0);
        play.session.campaign_start.reset();
        auto menu = app::open_main_menu(play.options, play.session);
        REQUIRE(menu.has_value());
        play.stack.request(ui::Transition::restart(std::move(*menu)));
        std::optional<bool> answer;
        app::TutorialOffer offer(play.session, play.stack, true, [&](bool said) { answer = said; });
        const auto go = [&](int ticks) {
            for (int i = 0; i < ticks; ++i) {
                play.stack.tick();
                offer.tick();
                play.stack.draw(play.surface);
                offer.draw(play.surface);
            }
        };
        ui::InputEvent key;
        key.type = ui::InputEvent::Type::key_down;
        key.key = pressed;
        for (int i = 0; i < 2000 && !offer.layer().shown(); ++i) {
            go(1);
        }
        REQUIRE(offer.layer().shown());
        // A click on NO that was meant for the start.
        const render::Rect no = offer.layer().layout().value().buttons.at(1);
        const render::Point at{no.x + no.w / 2, no.y + no.h / 2};
        CHECK(offer.mouse(mouse(ui::InputEvent::Type::mouse_down, at)));
        CHECK(offer.mouse(mouse(ui::InputEvent::Type::mouse_up, at)));
        for (int waited = 0; waited + 30 < app::TutorialOffer::kReadTicks; waited += 30) {
            CHECK(offer.key(key));  // nobody below gets it either
            CHECK_FALSE(answer);
            CHECK(offer.layer().shown());
            go(30);
        }
        CHECK(answer == std::nullopt);
        go(app::TutorialOffer::kReadTicks);
        ui::InputEvent explain = key;
        explain.key = ui::Key::enter;
        explain.shift = true;
        CHECK(offer.key(explain));  // the key that explains is no answer (#2688)
        CHECK(answer == std::nullopt);
        CHECK(offer.layer().shown());
        CHECK(offer.key(key));
        CHECK(answer == (pressed == ui::Key::enter));
    }
}

TEST_CASE("tutorial: a ship that has flown all its way does not hold up the battle (needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("tutorial-stranded");
    Play play(dir, root, 0, 40);
    constexpr std::size_t kBattle = 24;                    // the first step of the battle
    constexpr std::array<std::uint16_t, 2> kGuards{6, 7};  // their places among the ships of the map
    bool stranded = false;
    while (!play.over() && play.ticks < kMostTicks) {
        play.step();
        const auto* battle = dynamic_cast<const ui::TacticalScreen*>(play.stack.top());
        if (!stranded && battle != nullptr && battle->run() != nullptr && battle->waiting() &&
            play.guide->step() + 1 >= kBattle) {
            const auto& grid = battle->run()->state.grid;
            stranded = std::ranges::none_of(grid, [](auto cell) { return cell == sim::kGridLegal; });
            // Past the guide: the ship flies to and fro until nothing of its way is left.
            ui::GuideAnswer to;
            battle->guide_place({.part = ui::GuidePart::near_ship, .ships = kGuards}, to);
            if (!stranded && to.mark) {
                for (const auto type : {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down,
                                        ui::InputEvent::Type::mouse_up}) {
                    play.stack.handle(mouse(type, to.click));
                }
            }
        }
        if (!play.guide->running() && play.stack.top()->name() == "titled-box") {
            ui::InputEvent enter;
            enter.type = ui::InputEvent::Type::key_down;
            enter.key = ui::Key::enter;
            play.stack.next_key_counts();  // no player: the test does not wait
            play.stack.handle(enter);
        }
    }
    INFO("stopped at '" << play.stack.top()->name() << "', step " << play.guide->step() + 1);
    CHECK(stranded);
    CHECK(play.over());
}

TEST_CASE("tutorial: a click on a star that opens the colony does not hold it up (needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("tutorial-colony-click");
    Play play(dir, root, 0, 40);
    play.session.options.auto_select_colony = true;  // a setting of the player
    constexpr std::size_t kLook = 6;                 // the step that shows the home star
    bool colony = false;
    while (play.guide->step() <= kLook && play.ticks < 4000) {
        play.step();
        colony = colony || (play.guide->step() == kLook && play.stack.top()->name() == "colony");
    }
    INFO("stopped at '" << play.stack.top()->name() << "', step " << play.guide->step() + 1);
    CHECK(colony);
    CHECK(play.guide->step() == kLook + 1);
}

TEST_CASE("tutorial: the map first shows the home star, and any input ends that (needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    constexpr std::size_t kLook = 6;  // the step that shows the home star
    constexpr std::uint16_t kHome = 4;
    // 0: nobody touches it, 1: a click where SKIP STEP will be, 2: a key, 3: the right button, 4: calm pictures
    std::vector<std::vector<std::uint8_t>> ends;
    for (int way = 0; way < 5; ++way) {
        INFO("way " << way);
        AccessSettings look;
        look.calm = way == 4;
        const fs::path root = test::unique_root("tutorial-look");
        Play play(dir, root, 0, 40);
        ui::set_access_look(look);
        const auto map = [&] { return dynamic_cast<const ui::GalaxyMapScreen*>(play.stack.top()); };
        int seen = 0;
        while (!(play.guide->step() == kLook && play.guide->layer().shown()) && play.ticks < 4000) {
            play.step();
            if (map() == nullptr || !map()->visiting()) {
                continue;
            }
            ++seen;
            CHECK_FALSE(play.guide->layer().shown());
            if (seen != 50 || way == 0) {
                continue;
            }
            const render::Point star =
                map()->viewport().to_screen(map()->view().stars[kHome].x, map()->view().stars[kHome].y);
            if (way == 2) {
                ui::InputEvent key;
                key.type = ui::InputEvent::Type::key_down;
                key.key = ui::Key::character;
                key.character = 't';  // would end the turn
                CHECK(play.guide->key(key));
            } else {
                for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                    ui::InputEvent e = mouse(type, star);
                    e.button = way == 3 ? ui::MouseButton::right : ui::MouseButton::left;
                    if (!play.guide->mouse(e)) {
                        play.stack.handle(e);
                    }
                }
            }
            REQUIRE(map() != nullptr);  // the click opened nothing
            CHECK_FALSE(map()->visiting());
        }
        REQUIRE(play.guide->step() == kLook);
        REQUIRE(map() != nullptr);
        CHECK((way == 4 ? seen == 0 : way == 0 ? (seen > 150 && seen < 240) : seen == 50));
        CHECK(play.session.map_camera == ui::MapCamera{});
        CHECK(play.session.save->header.stardate_x10 == 35000);
        auto bytes = save::serialize_save(*play.session.save, "look");
        REQUIRE(bytes.has_value());
        ends.emplace_back(bytes->begin(), bytes->end());
        // SKIP STEP goes on from here, and the look does not come again.
        for (int i = 0; i < 1500 && play.guide->step() == kLook; ++i) {
            play.step();
            CHECK((map() == nullptr || !map()->visiting()));
        }
        CHECK(play.guide->step() == kLook + 1);
        ui::set_access_look({});
    }
    for (const auto& end : ends) {
        CHECK(end == ends.front());
    }
}

TEST_CASE("tutorial: only the marked place reacts, the game menu always does (needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("tutorial-lock");
    Play play(dir, root, 0, 0);
    const auto click = [&](render::Point at) {  // as the program hands it on
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e = mouse(type, at);
            if (!play.guide->mouse(e)) {
                play.stack.handle(e);
            }
        }
        for (int i = 0; i < 8; ++i) {
            play.step();
        }
    };
    for (int i = 0; i < 8; ++i) {
        play.step();
    }
    REQUIRE(play.stack.top()->name() == "new-game-options");
    REQUIRE(play.guide->layer().layout());
    click({168, 156});  // the picture of the difficulty: nothing opens and nothing changes
    CHECK(play.stack.top()->name() == "new-game-options");
    click({480, 403});  // ACCEPT waits until both pages were read
    CHECK(play.stack.top()->name() == "new-game-options");
    const auto button = [&](std::size_t n) {
        const render::Rect r = play.guide->layer().layout()->buttons.at(n);
        return render::Point{r.x + r.w / 2, r.y + r.h / 2};
    };
    click(button(0));  // NEXT
    click({480, 403});
    CHECK(play.stack.top()->name() == "rules");
    // Every step until the map is done by SKIP STEP.
    for (int i = 0; i < 4000 && !(play.stack.top()->name() == "galaxy-map" && play.guide->layer().shown()); ++i) {
        if (i % 30 == 0 && play.guide->layer().layout()) {
            click(button(0));
        }
        play.step();
    }
    REQUIRE(play.stack.top()->name() == "galaxy-map");
    const auto revision = play.session.revision;
    click({576, 454});  // TURN
    click({48, 453});   // COLONIES
    CHECK(play.stack.top()->name() == "galaxy-map");
    CHECK(play.session.revision == revision);
    CHECK(play.session.save->header.stardate_x10 == 35000);
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    key.key = ui::Key::character;
    key.character = 'p';
    CHECK(play.guide->key(key));
    key.key = ui::Key::function;
    key.number = 10;
    CHECK_FALSE(play.guide->key(key));
    // GAME always reaches the map (the menu behind it is the program's).
    ui::InputEvent game = mouse(ui::InputEvent::Type::mouse_down, {278, 13});
    CHECK_FALSE(play.guide->mouse(game));
    ui::InputEvent turn = mouse(ui::InputEvent::Type::mouse_down, {576, 454});
    CHECK(play.guide->mouse(turn));
}

TEST_CASE("tutorial: it is played to its end with keys alone (#1412, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][mark][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("tutorial-keys");
    fs::create_directories(root / "saves");
    Play play(dir, root, 0, 0);
    bool won = false;
    while (!play.over() && play.ticks < kMostTicks) {
        play.step();
        if (play.ticks % 30 == 0) {
            ui::InputEvent enter;
            enter.type = ui::InputEvent::Type::key_down;
            enter.key = ui::Key::enter;
            if (!play.guide->key(enter)) {
                play.stack.next_key_counts();  // no player: the test does not wait
                play.stack.handle(enter);
            }
        }
        won = won || (play.session.campaign && play.session.campaign->state.result == "won");
    }
    INFO("stopped at '" << play.stack.top()->name() << "', step " << play.guide->step() + 1 << ", " << play.ticks
                        << " ticks");
    CHECK(play.over());
    CHECK(won);
}

TEST_CASE("tutorial: it speaks on the start screens after another campaign was left by NEW GAME (needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("tutorial-after-campaign");
    fs::create_directories(root / "saves");
    Play play(dir, root, 0, 0);
    play.options.campaign_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns");
    // NEW GAME and CANCEL leave a campaign that may be saved where it was: its game stays in the session (#2274).
    auto left = std::make_shared<app::CampaignGame>();
    REQUIRE(play.session.campaign_start);
    left->package = play.session.campaign_start->package;
    play.session.campaign = left;
    play.session.campaign_start.reset();
    const auto go = [&play](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            play.stack.tick();
            play.guide->tick();
            play.stack.draw(play.surface);
        }
    };
    auto menu = app::open_main_menu(play.options, play.session);
    REQUIRE(menu.has_value());
    play.stack.request(ui::Transition::restart(std::move(*menu)));
    play.stack.request(app::open_tutorial(play.options, play.session));
    go(100);
    CHECK(play.stack.top()->name() == "new-game-options");
    CHECK_FALSE(play.session.campaign);
    CHECK(play.guide->running());
    CHECK(play.guide->step() == 0);
}
