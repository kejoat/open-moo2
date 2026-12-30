// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The second half of a double click, and Enter with a held button, do not answer what the player has not seen (#2272,
// docs/design/turn-moments.md), without game data. In Classic both clicks count.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "editor_desk.hpp"
#include "key_walk.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/build_lists_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/rules_change_screen.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "wait_battle.hpp"

using namespace openmoo2;
using openmoo2::test::KeyWalk;
using ui::Key;

namespace {

render::Point middle(const render::Rect& r) {
    return {r.x + (r.w / 2), r.y + (r.h / 2)};
}

void mouse(ui::ScreenStack& stack, ui::InputEvent::Type type, render::Point at, int clicks) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = ui::MouseButton::left;
    e.clicks = clicks;
    stack.handle(e);
}

// One click; `clicks` = which one of a series.
void click(ui::ScreenStack& stack, render::Point at, int clicks) {
    mouse(stack, ui::InputEvent::Type::mouse_move, at, clicks);
    mouse(stack, ui::InputEvent::Type::mouse_down, at, clicks);
    mouse(stack, ui::InputEvent::Type::mouse_up, at, clicks);
}

void wait(ui::ScreenStack& stack, int ticks) {
    for (int n = 0; n < ticks; ++n) {
        stack.tick();
    }
}

// The Rules window of a running game: ACCEPT opens the warning.
class Accepts final : public ui::Screen {
public:
    explicit Accepts(int& changed) : changed_(changed) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "accepts"; }
    ui::Transition handle(const ui::InputEvent& event) override {
        if (event.type != ui::InputEvent::Type::mouse_down || !ui::rules_button_rect(1).contains(event.pos)) {
            return ui::Transition::stay();
        }
        return ui::Transition::push(std::make_unique<ui::RulesChangeScreen>(
            nullptr, std::span<const sim::RuleOptionDef>{}, sim::RuleChanges{}, ui::RulesChangeFacts{},
            [this] {
                ++changed_;
                return std::string{};
            },
            Language::english));
    }
    void draw(ui::Surface& /*surface*/) override {}

private:
    int& changed_;
};

}  // namespace

TEST_CASE("a double click on ACCEPT does not change the rules of a running game (#2272)", "[ui][screens][clicks]") {
    const bool classic = GENERATE(false, true);
    CAPTURE(classic);
    int changed = 0;
    ui::ScreenStack stack;
    stack.set_original_keys([classic] { return classic; });
    stack.push(std::make_unique<Accepts>(changed));
    const render::Point at = middle(ui::rules_button_rect(1));
    click(stack, at, 1);
    REQUIRE(stack.size() == 2);
    click(stack, at, 2);
    CHECK(changed == (classic ? 1 : 0));
    if (!classic) {
        CHECK(stack.size() == 2);
        click(stack, at, 1);
        CHECK(changed == 1);
    }
}

TEST_CASE("a button of the beaten colony that comes under the pointer is not clicked with it (#2272)",
          "[ui][battle][clicks]") {
    using Button = sim::ColonyPopupButton;
    const bool classic = GENERATE(false, true);
    const bool all = GENERATE(true, false);   // DROP ALL, or HALT
    const bool held = GENERATE(false, true);  // held while the last bombs fall by themselves
    CAPTURE(classic, all, held);
    std::vector<int> answers;
    int bombs = 3;
    auto made = std::make_unique<ui::ColonyPopup>(
        std::make_shared<ui::ColonyPopupArt>(),
        ui::ColonyPopup::Model{.view =
                                   [&bombs] {
                                       sim::ColonyPopupView v;
                                       v.population = 5;
                                       v.bombs = bombs;
                                       v.attacker.counts[1] = 4;
                                       v.mind_pick = true;
                                       v.mind_control = sim::MindControlRefusal::none;
                                       v.converter = true;
                                       return v;
                                   },
                               .drop = [&bombs] { return --bombs; },
                               .answer = [&answers](int a) { answers.push_back(a); }});
    const ui::ColonyPopup& popup = *made;
    ui::ScreenStack stack;
    stack.set_original_keys([classic] { return classic; });
    stack.push(std::move(made));
    wait(stack, 1);
    const ui::MarkFields fields = popup.mark_fields();
    const auto place = fields.named(static_cast<std::int64_t>(all ? Button::drop_all : Button::halt));
    REQUIRE(place);
    const render::Point at = middle(fields.places.at(*place));
    const auto fall = [&] {
        for (int n = 0; n < 600 && popup.bombing() != sim::BombingState::finished; ++n) {
            stack.tick();
        }
        REQUIRE(popup.bombing() == sim::BombingState::finished);
    };
    if (held) {
        mouse(stack, ui::InputEvent::Type::mouse_down, at, 1);
        fall();
        mouse(stack, ui::InputEvent::Type::mouse_up, at, 1);
        if (!classic) {
            CHECK(answers.empty());
        }
        return;
    }
    click(stack, at, 1);
    if (all) {
        fall();
    } else {
        wait(stack, 1);
        REQUIRE(popup.bombing() == sim::BombingState::halted);
    }
    click(stack, at, 2);
    if (all) {
        CHECK(answers == (classic ? std::vector<int>{4} : std::vector<int>{}));
    } else {
        CHECK(popup.bombing() == (classic ? sim::BombingState::falling : sim::BombingState::halted));
    }
}

TEST_CASE("the button that comes under the pointer with the last bomb rests for a moment (#2479)",
          "[ui][battle][clicks]") {
    using Button = sim::ColonyPopupButton;
    const bool classic = GENERATE(false, true);
    const bool by_letter = GENERATE(false, true);  // the letter of INVADE in place of the click
    CAPTURE(classic, by_letter);
    std::vector<int> answers;
    int bombs = 3;
    auto art = std::make_shared<ui::ColonyPopupArt>();
    art->keys[Button::invade] = 'i';
    auto made = std::make_unique<ui::ColonyPopup>(
        art, ui::ColonyPopup::Model{.view =
                                        [&bombs] {
                                            sim::ColonyPopupView v;
                                            v.population = 5;
                                            v.bombs = bombs;
                                            v.attacker.counts[1] = 4;
                                            return v;
                                        },
                                    .drop = [&bombs] { return --bombs; },
                                    .answer = [&answers](int a) { answers.push_back(a); }});
    const ui::ColonyPopup& popup = *made;
    ui::ScreenStack stack;
    stack.set_original_keys([classic] { return classic; });
    stack.push(std::move(made));
    wait(stack, 1);
    const auto place_of = [&popup](Button b) {
        const ui::MarkFields fields = popup.mark_fields();
        const auto place = fields.named(static_cast<std::int64_t>(b));
        REQUIRE(place);
        return fields.places.at(*place);
    };
    const render::Point halt = middle(place_of(Button::halt));
    const auto press = [&] {
        if (by_letter) {
            stack.handle({.key = Key::character, .character = 'i'});
        } else {
            click(stack, halt, 1);
        }
    };
    SECTION("just before the last bomb the click is HALT") {
        for (int n = 0; n < 600 && bombs > 1; ++n) {
            stack.tick();
        }
        REQUIRE(bombs == 1);
        click(stack, halt, 1);
        CHECK(popup.bombing() == sim::BombingState::halted);
        CHECK(answers.empty());
    }
    SECTION("within the moment it does nothing, after it it is INVADE") {
        for (int n = 0; n < 600 && popup.bombing() != sim::BombingState::finished; ++n) {
            stack.tick();
        }
        REQUIRE(popup.bombing() == sim::BombingState::finished);
        REQUIRE(place_of(Button::invade).contains(halt));
        press();
        if (classic) {
            CHECK(answers == std::vector<int>{3});  // as it was
            return;
        }
        CHECK(answers.empty());
        wait(stack, ui::kMarkRestTicks - 1);
        press();
        CHECK(answers.empty());
        wait(stack, 1);
        press();
        CHECK(answers == std::vector<int>{3});
    }
}

TEST_CASE("a double click on a page line of an audience's list chooses nothing on the next page (#2272)",
          "[ui][audience][clicks]") {
    const bool classic = GENERATE(false, true);
    const int technologies = GENERATE(13, 30);  // two pages, three pages
    CAPTURE(classic, technologies);
    sim::AudienceView v;
    v.viewer = 0;
    v.empire = 2;
    v.enabled = {true, false, true, true, false, true, true, true};
    v.offers.demand.fill(true);
    v.messages = {31, 32, 33, 34, 35, 36, 37, 38};
    for (std::uint16_t k = 0; k < technologies; ++k) {
        v.offers.demand_techs.push_back(static_cast<std::uint16_t>(k + 1));
    }
    auto art = std::make_shared<ui::AudienceArt>();
    art->message = "hello";
    art->demand_menu = {"what?", {"0", "1", "2", "3", "4", "5", "tech", "system", "8", "cancel"}};
    art->cancel = "cancel";
    art->next_page = "next";
    art->previous_page = "previous";
    art->replies[0x25] = {"pity"};
    auto made = std::make_unique<ui::AudienceScreen>(std::move(v), art);
    std::vector<std::string> sent;
    ui::AudienceHandlers handlers;
    handlers.send = [&sent](const sim::Command& c, bool /*preview*/) {
        sent.push_back(sim::to_text(c));
        return sim::CommandResult{};
    };
    made->set_handlers(std::move(handlers));
    const ui::AudienceScreen& screen = *made;
    KeyWalk walk(std::move(made), classic);
    walk.wait(1);
    walk.press({classic ? Key::enter : Key::space});  // the entrance
    walk.wait(ui::AudienceScreen::kTicksPerFrame);
    const auto line = [&](std::size_t entry) { return middle(screen.held_buttons().at(entry).field); };
    const auto one = [&](std::size_t entry) {
        walk.wait(60);
        click(walk.stack, line(entry), 1);
    };
    one(1);  // demand: the second entry that is on
    REQUIRE(screen.state().level == ui::AudienceLevel::demand);
    one(6);
    REQUIRE(screen.state().level == ui::AudienceLevel::pick);
    REQUIRE(screen.state().pick.entries.size() == 13);
    one(11);  // the next page
    REQUIRE(screen.state().pick.entries.front() == "previous");
    if (technologies == 30) {
        one(12);  // the last page
        REQUIRE(screen.state().pick.entries.size() == 10);
        walk.wait(60);
        // "previous" comes to the same line again: two quick clicks turn two pages, the third chooses nothing.
        const render::Point back = line(0);
        click(walk.stack, back, 1);
        click(walk.stack, back, 2);
        REQUIRE(screen.state().pick.entries.size() == 13);
        click(walk.stack, back, 3);
        CHECK(sent.size() == (classic ? 1U : 0U));
        return;
    }
    walk.wait(60);
    const render::Point first = line(0);
    click(walk.stack, first, 1);
    REQUIRE(screen.state().pick.entries.size() == 13);
    click(walk.stack, first, 2);
    if (classic) {
        CHECK(sent.size() == 1);
        return;
    }
    CHECK(sent.empty());
    click(walk.stack, first, 1);
    CHECK(sent.size() == 1);
}

TEST_CASE("a double click on DELETE does not delete a build list (#2272)", "[ui][build-lists][clicks]") {
    const bool classic = GENERATE(false, true);
    CAPTURE(classic);
    auto made = std::make_unique<ui::BuildListsScreen>(ui::BuildListsArt{},
                                                       std::vector<BuildList>{{"one", BuildListStart::none, {1}}},
                                                       ui::BuildListsScreen::Place{}, ui::BuildListsScreen::Hooks{});
    const ui::BuildListsScreen& screen = *made;
    ui::ScreenStack stack;
    stack.set_original_keys([classic] { return classic; });
    stack.push(std::move(made));
    wait(stack, 1);
    const render::Point at = middle(ui::build_lists_button_rect(3));
    click(stack, at, 1);
    REQUIRE(screen.lists().size() == 1);
    click(stack, at, 2);
    // The window is the Remake's only; the stack's rule is what Classic is checked with.
    CHECK(screen.lists().size() == (classic ? 0U : 1U));
    if (!classic) {
        click(stack, at, 1);
        CHECK(screen.lists().empty());
    }
}

TEST_CASE("a triple click on DELETE does not delete the next build list too (#2272)", "[ui][build-lists][clicks]") {
    auto made = std::make_unique<ui::BuildListsScreen>(
        ui::BuildListsArt{},
        std::vector<BuildList>{{"one", BuildListStart::none, {1}}, {"two", BuildListStart::none, {2}}},
        ui::BuildListsScreen::Place{}, ui::BuildListsScreen::Hooks{});
    const ui::BuildListsScreen& screen = *made;
    ui::ScreenStack stack;
    stack.set_original_keys([] { return false; });
    stack.push(std::move(made));
    wait(stack, 1);
    const render::Point at = middle(ui::build_lists_button_rect(3));
    click(stack, at, 1);  // asks
    wait(stack, 60);
    for (const int clicks : {1, 2, 3}) {  // deletes the first, asks for the second, must not delete it
        click(stack, at, clicks);
    }
    CHECK(screen.lists().size() == 1);
}

TEST_CASE("Enter with a held mouse button does not agree to a question that weighs (#2272)",
          "[ui][boxes][mark][clicks]") {
    const bool weighs = GENERATE(false, true);
    CAPTURE(weighs);
    std::vector<bool> answers;
    auto box =
        std::make_unique<ui::ConfirmBoxScreen>(nullptr, nullptr, "?", [&answers](bool yes) { answers.push_back(yes); });
    if (weighs) {
        box->set_weighs();
    }
    KeyWalk walk(std::move(box));
    walk.wait(1);
    mouse(walk.stack, ui::InputEvent::Type::mouse_down, {5, 5}, 1);  // beside YES and NO
    walk.press({Key::enter, Key::space});
    if (!weighs) {
        CHECK(answers == std::vector<bool>{true});
        return;
    }
    CHECK(answers.empty());
    walk.letter('y');
    CHECK(answers == std::vector<bool>{true});
}

TEST_CASE("a double click on RETREAT sends one ship away, on DONE it ends two turns (#2272)",
          "[ui][tactical][clicks]") {
    const bool classic = GENERATE(false, true);
    const bool retreat = GENERATE(true, false);
    CAPTURE(classic, retreat);
    test::WaitBattle p;
    const ui::TacticalScreen& screen = *p.screen;
    for (int i = 1; i < p.state->combat.count; ++i) {  // every ship can flee
        p.state->combat.ships.w8(i, test::sf::drive, 2);
        p.state->combat.ships.w16(i, test::sf::speed, 10);
    }
    ui::ScreenStack stack;
    stack.set_original_keys([classic] { return classic; });
    stack.set_fade_speed(0);
    stack.push(std::move(p.screen));
    const auto button = retreat ? ui::TacticalButton::retreat : ui::TacticalButton::done;
    const auto& hit = ui::kTacticalButtons.at(static_cast<std::size_t>(button)).hit;
    const render::Point at{(hit.x1 + hit.x2) / 2, (hit.y1 + hit.y2) / 2};
    const auto settle = [&] {
        for (int n = 0; n < 5000 && !screen.waiting() && !screen.ended(); ++n) {
            stack.tick();
        }
        REQUIRE(screen.waiting());
    };
    wait(stack, 1);
    click(stack, at, 1);
    settle();
    REQUIRE(p.state->current == p.other);
    click(stack, at, 2);
    for (int n = 0; n < 5000 && !screen.waiting() && !screen.ended(); ++n) {
        stack.tick();
    }
    if (classic || !retreat) {
        CHECK((!screen.waiting() || p.state->current != p.other));
        return;
    }
    CHECK(screen.waiting());
    CHECK(p.state->current == p.other);
    click(stack, at, 1);  // a click of its own
    for (int n = 0; n < 5000 && !screen.waiting() && !screen.ended(); ++n) {
        stack.tick();
    }
    CHECK((!screen.waiting() || p.state->current != p.other));
}

TEST_CASE("editor: a double click does not leave with unsaved work (#2272)", "[ui][editor][clicks]") {
    openmoo2::test::Desk d;  // with a folder that cannot be made
    d.desk->work = [] {
        auto work = editor::Work::begin("en", std::filesystem::path{std::string(4000, 'x')}, 1, test::made_up_look());
        REQUIRE(work.has_value());
        return std::move(*work);
    }();
    d.fields.type("Mine");
    const render::Point at = middle(d.spot(ui::editor_spot::kBack).rect);
    click(d.fields.stack, at, 1);
    CHECK(d.screen->status().starts_with("Not saved"));
    click(d.fields.stack, at, 2);
    CHECK(d.left == 0);
    click(d.fields.stack, at, 1);
    CHECK(d.left == 1);
}
