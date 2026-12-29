// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The dialogs of a human attacker without game data (issue #187): what a click or key answers, and the bombing that can
// be halted, resumed and finished at once.
#include "openmoo2/ui/battle_dialogs.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using ui::InputEvent;

namespace {

// Input events for the screen under test.
InputEvent mouse(InputEvent::Type type, render::Point at) {
    InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}

// Input events for the screen under test.
InputEvent key(ui::Key k, char character = 0) {
    InputEvent e;
    e.key = k;
    e.character = character;
    return e;
}

ui::Transition click(ui::Screen& screen, render::Point at) {
    return screen.handle(mouse(InputEvent::Type::mouse_down, at));
}

// Made-up art and view of the popup over an enemy colony.
std::shared_ptr<ui::ColonyPopupArt> popup_art() {
    auto art = std::make_shared<ui::ColonyPopupArt>();
    using B = sim::ColonyPopupButton;
    art->keys = {{B::bomb, 'b'}, {B::halt, 'h'}, {B::drop_all, 'a'}, {B::invade, 'i'}, {B::mind_control, 'm'}};
    art->refusals[sim::MindControlRefusal::no_cruiser] = "x";
    return art;
}

sim::ColonyPopupView colony(int bombs) {
    sim::ColonyPopupView v;
    v.population = 5;
    v.bombs = bombs;
    return v;
}

constexpr render::Point kLowest{380, 340};  // CANCEL
// Where the second button of that popup lies.
constexpr render::Point kSecond{380, 340 - ui::kColonyPopupButtonPitch};

}  // namespace

TEST_CASE("target dialog: planets, fleets and CLOSE are reported", "[ui][battle]") {
    auto art = std::make_shared<ui::StarSystemPopupArt>();
    ui::PopupPlanet planet;
    planet.orbit = 3;
    planet.dim = 20;
    planet.corner = {100, 60};
    art->planets.push_back(planet);
    ui::PopupIcon fleet;
    fleet.owner = 4;
    fleet.field = {20, 240, 16, 16};
    art->ships.push_back(fleet);
    std::vector<std::pair<ui::TargetPick::Kind, int>> picks;
    ui::TargetDialog dialog(art, [&picks](const ui::TargetPick& p) {
        picks.emplace_back(p.kind, p.value);
        return ui::Transition::stay();
    });
    const render::Point o = ui::kArrivalReportOrigin;
    (void)dialog.handle(mouse(InputEvent::Type::mouse_down, {o.x + 5, o.y + 5}));  // nothing there
    CHECK(picks.empty());
    (void)dialog.handle(mouse(InputEvent::Type::mouse_down, {o.x + 105, o.y + 65}));
    (void)dialog.handle(mouse(InputEvent::Type::mouse_down, {o.x + 25, o.y + 245}));
    (void)dialog.handle(
        mouse(InputEvent::Type::mouse_down, {o.x + ui::kPopupCloseButton.x + 3, o.y + ui::kPopupCloseButton.y + 3}));
    (void)dialog.handle(key(ui::Key::escape));
    using K = ui::TargetPick::Kind;
    CHECK(picks == std::vector<std::pair<K, int>>{{K::planet, 3}, {K::fleet, 4}, {K::none, 0}, {K::none, 0}});
}

TEST_CASE("colony popup: buttons and keys give the original's answers", "[ui][battle]") {
    std::vector<int> answers;
    const auto open = [&answers](sim::ColonyPopupView v) {
        return ui::ColonyPopup(popup_art(), {[v] { return v; }, {}, [&answers](int a) { answers.push_back(a); }});
    };
    auto popup = open(colony(7));
    CHECK(click(popup, kSecond).kind == ui::Transition::Kind::pop);
    CHECK(click(popup, kLowest).kind == ui::Transition::Kind::pop);
    CHECK(popup.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
    CHECK(popup.handle(key(ui::Key::character, 'b')).kind == ui::Transition::Kind::pop);
    CHECK(popup.handle(key(ui::Key::character, 'i')).kind == ui::Transition::Kind::stay);  // no troops: no button
    CHECK(answers == std::vector<int>{2, -1, -1, 2});

    answers.clear();
    sim::ColonyPopupView v = colony(7);
    v.attacker.counts[1] = 4;
    v.mind_pick = true;
    v.mind_control = sim::MindControlRefusal::no_cruiser;
    auto refused = open(v);
    CHECK(refused.handle(key(ui::Key::character, 'm')).kind == ui::Transition::Kind::push);  // the reason
    CHECK(answers.empty());
    v.mind_control = sim::MindControlRefusal::none;
    auto allowed = open(v);
    CHECK(allowed.handle(key(ui::Key::character, 'm')).kind == ui::Transition::Kind::pop);
    CHECK(allowed.handle(key(ui::Key::character, 'i')).kind == ui::Transition::Kind::pop);
    CHECK(answers == std::vector<int>{4, 3});
}

// As in the original (2026-12-23): where the mouse button is let go counts, wherever it went down.
TEST_CASE("colony popup: a button counts when the mouse button is let go on it (#252)", "[ui][battle]") {
    std::vector<int> answers;
    ui::ScreenStack stack;
    const auto open = [&] {
        stack.reset(std::make_unique<ui::ColonyPopup>(
            popup_art(),
            ui::ColonyPopup::Model{[] { return colony(7); }, {}, [&answers](int a) { answers.push_back(a); }}));
    };
    const auto drag = [&stack](render::Point from, render::Point to) {
        stack.handle(mouse(InputEvent::Type::mouse_down, from));
        stack.handle(mouse(InputEvent::Type::mouse_move, to));
        stack.handle(mouse(InputEvent::Type::mouse_up, to));
    };
    open();
    drag(kLowest, {5, 5});
    CHECK(answers.empty());
    drag(kLowest, kSecond);
    open();
    drag({5, 5}, kLowest);
    CHECK(answers == std::vector<int>{2, -1});
}

TEST_CASE("colony popup: the bombing is halted, resumed and finished", "[ui][battle]") {
    int bombs = 6;
    std::optional<int> answer;
    ui::ColonyPopup popup(popup_art(), {[&bombs] { return colony(bombs); }, [&bombs] { return --bombs; },
                                        [&answer](int a) { answer = a; }});
    const auto wait = [&popup](int ticks) {
        for (int k = 0; k < ticks; ++k) {
            (void)popup.tick();
        }
    };
    wait(17);
    CHECK(bombs == 5);  // one hit every fifth pass; a pass is one timer tick, 3.3 ticks of the 60 a second screen clock
    (void)popup.handle(key(ui::Key::character, 'h'));
    CHECK(popup.bombing() == sim::BombingState::halted);
    wait(100);
    CHECK(bombs == 5);
    (void)popup.handle(key(ui::Key::character, 'b'));
    CHECK(popup.bombing() == sim::BombingState::falling);
    wait(17);
    CHECK(bombs == 4);
    (void)popup.handle(key(ui::Key::character, 'a'));
    wait(3);
    CHECK(bombs == 0);
    CHECK(popup.bombing() == sim::BombingState::finished);
    CHECK_FALSE(answer.has_value());
    ui::Surface surface;
    popup.draw(surface);  // without pictures only the box is cleared
    CHECK(popup.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
    CHECK(answer == -1);
}

TEST_CASE("colony popup: a bombing that opens halted waits for the player (#2188)", "[ui][battle]") {
    int bombs = 6;
    ui::ColonyPopup popup(popup_art(), {.view = [&bombs] { return colony(bombs); },
                                        .drop = [&bombs] { return --bombs; },
                                        .answer = [](int) {},
                                        .halted = true});
    const auto wait = [&popup](int ticks) {
        for (int k = 0; k < ticks; ++k) {
            (void)popup.tick();
        }
    };
    CHECK(popup.bombing() == sim::BombingState::halted);
    wait(600);
    CHECK(bombs == 6);
    (void)popup.handle(key(ui::Key::character, 'b'));
    CHECK(popup.bombing() == sim::BombingState::falling);
    wait(200);
    CHECK(bombs == 0);
    CHECK(popup.bombing() == sim::BombingState::finished);
}

TEST_CASE("combat report: the columns and lines of the report", "[ui][battle]") {
    ui::CombatReport r;
    r.title = "T";
    r.attacker = "A";
    r.defender = "D";
    r.start = "S";
    r.killed = "K";
    r.result = "R";
    r.rows.push_back({"hulls", "2", "-", "1", "1"});
    r.rows.push_back({"base", "", "", "1", "-"});
    const auto texts = ui::combat_report_texts(r);
    // names (line 0), headings (line 1, the killed ones relative), 2 rows, the result two lines below the last row
    CHECK(texts.front().text == "A");
    CHECK(texts.front().line == 0);
    CHECK(texts[3].relative);
    int rows = 0;
    for (const auto& t : texts) {
        rows += t.line == 2 || t.line == 3 ? 1 : 0;
    }
    CHECK(rows == 5 + 3);  // a row with both sides has five texts, the base row three
    CHECK(texts.back().text == "R");
    CHECK(texts.back().line == 6);
    CHECK(texts.back().centred);
}

TEST_CASE("colony popup: the planet leaves the colours of the empires 9 to 13 alone (#901)", "[ui][battle][empires]") {
    // A map palette with the greens the new colours are made from.
    formats::Vga6Palette map{};
    for (std::uint8_t i = 0; i < 10; ++i) {
        map[110U + i] = {0, static_cast<std::uint8_t>(9 + 6 * i), 0};
    }
    auto art = popup_art();
    formats::PalettePart part;
    part.start = 224;
    auto planet = std::make_shared<render::Sprite>();
    planet->size = {32, 1};
    planet->coding = render::Sprite::Coding::raw;
    for (std::uint8_t k = 0; k < 32; ++k) {
        part.colours.push_back({static_cast<std::uint8_t>(20 + k), 5, static_cast<std::uint8_t>(k)});
        planet->bytes.push_back(static_cast<std::uint8_t>(224 + k));
    }
    art->planet_part = part;
    art->planet = planet;
    // The shown colours of the planet, in the middle of the box.
    const auto shown = [&](const ui::Surface& s) {
        const render::Rect& box = ui::kColonyPopupBox;
        const render::Point at{(2 * box.x + box.w) / 2 - 16, (2 * box.y + box.h) / 2};
        std::vector<formats::Vga6> out;
        for (std::int32_t x = 0; x < 32; ++x) {
            out.push_back(s.palette()[s.pixels().at({at.x + x, at.y})]);
        }
        return out;
    };
    ui::Surface eight;
    eight.set_palette(map);
    ui::draw_colony_popup(eight, *art, colony(3), nullptr, {}, std::nullopt);
    CHECK(shown(eight) == part.colours);
    CHECK(eight.palette()[224] == part.colours.front());  // up to eight empires: the original's entries
    CHECK(eight.palette()[255] == part.colours.back());

    ui::add_empire_colours(map, ui::kMapEmpires);
    ui::Surface thirteen;
    thirteen.set_palette(map);
    ui::draw_colony_popup(thirteen, *art, colony(3), nullptr, {}, std::nullopt);
    for (const ui::SpareEntry& e : ui::kMapEmpires.spare) {
        INFO("entry " << int{e.entry});
        CHECK(thirteen.palette()[e.entry] == map[e.entry]);
    }
    CHECK(shown(thirteen) == part.colours);
}

TEST_CASE("target dialog: what lies under the pointer stands still while CLOSE is held (#348)", "[ui][battle]") {
    auto art = std::make_shared<ui::StarSystemPopupArt>();
    auto owned = std::make_unique<ui::TargetDialog>(art, [](const ui::TargetPick&) { return ui::Transition::stay(); });
    const std::vector<ui::HeldButton> buttons = owned->held_buttons();
    REQUIRE(buttons.size() == 2);
    CHECK(buttons[0].still);
    // The star system box of the map has the same CLOSE.
    const ui::StarSystemPopup box(art, {0, 0}, {});
    REQUIRE_FALSE(box.held_buttons().empty());
    CHECK(box.held_buttons().front().still);
    std::vector<InputEvent> seen;
    ui::ScreenStack stack;
    stack.push(std::make_unique<openmoo2::test::HeldProbe>(buttons, seen));
    const render::Point close{buttons[0].field.x + 3, buttons[0].field.y + 3}, other{100, 100};
    stack.handle(mouse(InputEvent::Type::mouse_down, close));
    seen.clear();
    stack.handle(mouse(InputEvent::Type::mouse_move, other));
    CHECK(seen.empty());
}
