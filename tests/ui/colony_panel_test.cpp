// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The texts and readouts of the colony screen (issue #244) with synthetic pictures and strings
// (colony_panel_fixture.hpp). The comparison with the original's pictures: colony_screen_data_test.cpp.
#include "openmoo2/ui/colony_panel.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "click_parts.hpp"
#include "colony_panel_fixture.hpp"
#include "height_change.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/colony_send_box.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// The made-up strings of colony_panel_fixture.hpp as screen texts.
ui::ColonyPanelTexts texts() {
    ui::ColonyPanelTexts t;
    t.e = std::make_shared<const formats::StringTable>(formats::StringTable{.strings = test::panel_e_strings()});
    t.h = std::make_shared<const formats::StringTable>(formats::StringTable{.strings = test::numbered('h', 400)});
    t.tech = std::make_shared<const std::vector<std::string>>(test::numbered('t', 470));
    return t;
}

// One colonist as the panel sees it.
sim::PopSight pop(std::uint8_t empire, std::uint8_t job, bool employed = true, bool conquered = false) {
    return {.race = 1,
            .job = job,
            .employed = employed,
            .conquered = conquered,
            .empire = empire,
            .kind = empire == 9   ? sim::PopKind::native
                    : empire == 8 ? sim::PopKind::android
                                  : sim::PopKind::ordinary};
}

// A colony and its panel with made-up values.
sim::ColonyView colony() {
    sim::ColonyView v;
    v.colony = 2;
    v.population = 4;
    v.planet_type = 5;
    v.owner_race = 2;
    v.buildings[1] = v.buildings[5] = v.buildings[41] = true;
    v.pops = {pop(0, 0), pop(8, 1), pop(0, 1, true, true), pop(9, 0)};
    return v;
}

sim::ColonyPanelView panel() {
    sim::ColonyPanelView v;
    v.colony = 2;
    v.star_name = "A";
    v.planet_numeral = "II";
    v.focus = 1;
    v.employed = 4;
    v.growth_store = 2075;
    v.growth = 61;
    v.marines = 2;
    v.armour = 1;
    v.morale = 5;
    v.races = {"R0"};
    v.head = {.item = -3, .cost = 100, .progress = 50, .turns = 4};
    v.planets[0] = {.present = true, .planet = 1, .planet_type = 3, .size = 4, .gravity = 2, .richness = 0};
    v.planets[2] = {.present = true, .planet = 2, .kind = 1};
    v.planets[3] = {.present = true,
                    .planet = 3,
                    .colony = 2,
                    .own = true,
                    .population = 4,
                    .max_population = 9,
                    .owner_race = "R0"};
    v.own_slot = 3;
    return v;
}

}  // namespace

TEST_CASE("colony panel: the texts are filled from the player's strings", "[ui][colony]") {
    const ui::ColonyPanelTexts t = texts();
    sim::ColonyPanelView v = panel();
    CHECK(t.title(v) == "[e601] at A II");
    v.focus = 0xFF;
    CHECK(t.title(v) == "[] at A II");
    v.planet_numeral = "I";  // the first planet has a word of its own
    CHECK(t.title(v) == "[] at A h160");
    v.settled = false;
    CHECK(t.title(v) == "lost A h160");
    CHECK(t.population(v) == "P 6,075 (+61)");
    CHECK(t.planet_line(v.planets[0]) == "e607/e721/e603/e546");
    CHECK(t.planet_line(v.planets[2]) == "{e186}");
    CHECK(t.planet_line(v.planets[3]) == "R0:::<4 of 9>");
    CHECK(t.item_name({.item = 7}) == "t302");
    CHECK(t.item_name({.item = -120, .label = "S", .refit = true}) == "e445 S");
    CHECK(t.item_name({.item = -120, .label = "S"}) == "S");
    // A support ship that is still built has the name of a mod (#2769), a refitted or finished one that of its record.
    ui::ColonyPanelTexts own = t;
    own.queued = {.own = {.colony = "Seed", .outpost = "", .transport = "Bus"}, .data = {.colony = "S"}};
    CHECK(own.item_name({.item = -120, .label = "S", .ship_kind = 1}) == "Seed");
    CHECK(own.item_name({.item = -120, .label = "S 4", .ship_kind = 1}) == "Seed 4");
    CHECK(own.item_name({.item = -120, .label = "S10", .ship_kind = 1}) == "Seed10");  // the short form of a long name
    CHECK(own.item_name({.item = -120, .label = "S1x", .ship_kind = 1}) == "Seed");
    CHECK(own.item_name({.item = -120, .label = "Sx1", .ship_kind = 1}) == "Seed");
    CHECK(own.item_name({.item = -120, .label = "S", .refit = true, .ship_kind = 1}) == "e445 S");
    CHECK(own.item_name({.item = -120, .label = "S"}) == "S");
    CHECK(own.item_name({.item = -120, .label = "P", .ship_kind = 4}) == "P");
    CHECK(own.item_name({.item = -12}) == "Seed");
    CHECK(own.item_name({.item = -17}) == t.item_name({.item = -17}));
    CHECK(t.cell_name(14) == "e322");  // houses and ruins have names of their own
    CHECK(t.cell_name(8) == "e452");
    CHECK(t.building_name(8) == "t303");
    CHECK(t.garrison(v, 0) == "2 of t457");
    CHECK(t.garrison(v, 1) == "1 of t458");
}

TEST_CASE("colony panel: a colonist is named by origin, race and job", "[ui][colony]") {
    ui::ColonyPanelTexts t = texts();
    const sim::ColonyPanelView v = panel();
    CHECK(t.colonist(v, pop(0, 0)) == "|R0||e291");
    CHECK(t.colonist(v, pop(0, 1, true, true)) == "e598|R0||e557");
    CHECK(t.colonist(v, pop(9, 0)) == "|e597||e291");
    CHECK(t.colonist(v, pop(8, 2)) == "|e179||e455");
    t.language = 4;  // the Italian data names the job first
    CHECK(t.colonist(v, pop(0, 1, true, true)) == "e557|R0|e598|");
}

TEST_CASE("colony panel: pictures and order of the colonists", "[ui][colony]") {
    CHECK(ui::colonist_picture(pop(0, 2)) == 13 + 5);
    CHECK(ui::colonist_picture(pop(0, 2, false)) == 13 + 5);  // the same picture without work
    CHECK(ui::colonist_picture(pop(0, 2, true, true)) == 13 + 12);
    CHECK(ui::colonist_picture(pop(9, 0)) == 0xAA);
    CHECK(ui::colonist_picture(pop(8, 1, false)) == 0xA9);
    // natives and androids last, conquered ones after the others of their kind, then by empire number
    const std::vector<sim::PopSight> pops = {pop(9, 0), pop(8, 0), pop(3, 0, true, true),
                                             pop(1, 0), pop(0, 0), pop(0, 1)};
    CHECK(ui::colonist_order(pops) == std::vector<std::size_t>{4, 5, 3, 2, 0, 1});
}

TEST_CASE("colony panel: the garrison row", "[ui][colony]") {
    const auto few = ui::garrison_row(3, 2);
    REQUIRE(few.size() == 2);
    CHECK((few[0].count == 3 && few[0].first == 0 && few[0].slots == 3 && !few[0].numbered));
    CHECK((few[1].kind == 1 && few[1].first == 3 && few[1].slots == 2));
    const auto many = ui::garrison_row(14, 7);  // no room for 21 icons: one icon and the number each
    REQUIRE(many.size() == 2);
    CHECK((many[0].numbered && many[0].count == 14 && many[0].slots == 3));
    CHECK((many[1].numbered && many[1].first == 3));
    const auto vehicles = ui::garrison_row(0, 2);
    REQUIRE(vehicles.size() == 1);
    CHECK((vehicles[0].kind == 1 && vehicles[0].first == 0));
    CHECK(ui::garrison_row(0, 0).empty());
}

TEST_CASE("colony panel: a building has the own name of a mod (#2490)", "[ui][colony][names]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-names"));
    ui::Assets assets(files);
    sim::ColonyPanelView numbers = panel();
    numbers.head = {.item = 7, .cost = 60, .progress = 0, .turns = 4};
    const auto texts_of = [&] {
        const auto art = ui::load_colony_screen_art(assets, colony(), &numbers);
        REQUIRE(art);
        return (*art)->panel->texts;
    };
    CHECK(texts_of().building_name(7) == "t302");
    assets.set_own_names({.things = {{302, "Yard of Ours"}}, .races = {}});
    CHECK(texts_of().building_name(7) == "Yard of Ours");
    CHECK(texts_of().item_name(numbers.head) == "Yard of Ours");
    CHECK(texts_of().building_name(8) == "t303");
    assets.set_own_names({});
    CHECK(texts_of().building_name(7) == "t302");
    // Classic takes none.
    ui::Assets classic(files, true);
    classic.set_own_names({.things = {{302, "Yard of Ours"}}, .races = {}});
    CHECK(classic.shown_tech_names()->get() == classic.tech_names()->get());
}

TEST_CASE("colony panel: pictures and their places", "[ui][colony]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-panel"));
    ui::Assets assets(files);
    sim::ColonyView view = colony();
    sim::ColonyPanelView numbers = panel();
    numbers.head = {.item = -110, .cost = 2000, .progress = 500, .turns = 4, .ship_picture = 7, .ship_colour = 2};
    numbers.officer = 5;
    numbers.officer_portrait = 2;
    auto art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_colony_screen(s, **art);
    const auto& px = s.pixels();
    // system panel: planet pictures centred at x 22, the mark of every line at x 9, the own line's mark animated
    CHECK(px.at({22, 24 + 14}) == 40 + 11 + 5 * 3 + 4);
    CHECK(px.at({22, 24 + 48 + 14}) == 40 + 0x3F);
    CHECK(px.at({9, 24 + 24 + 12}) == 40 + 0x41);
    CHECK(px.at({9, 24 + 72 + 12}) == 110);
    ui::draw_colony_screen(s, **art, {.clock = 50});
    CHECK(px.at({9, 24 + 72 + 12}) == 111);
    // garrison: race 2 infantry at slots 0 and 1, the vehicle at slot 2, standing on line 479
    CHECK(px.at({0, 474}) == 100 + 2 * 13 + 7);
    CHECK(px.at({30, 478}) == 100 + 2 * 13 + 7);
    CHECK(px.at({60, 474}) == 100 + (2 * 13 + 9) % 150);
    CHECK(px.at({0, 479}) == 0);
    // officer frame and portrait
    CHECK(px.at({544, 351}) == 86);
    CHECK(px.at({550, 357}) == 92);
    // morale 5: two good faces; -5 below: two bad ones
    CHECK(px.at({340, 35}) == 48);
    CHECK(px.at({370, 35}) == 48);
    CHECK(px.at({400, 35}) == 64);  // the darkened background
    // the ship under construction: colour 2, picture 7, centred at (578, 77) and drawn in the ship icon colours
    CHECK(px.at({578, 77}) != 0);
    // progress 500 of 2000: the back picture at frame 12, the front one 50 - 37 at 43 + 48 - 64 + 10 - 7
    CHECK(px.at({606, 43}) == 160 + 12);
    CHECK(px.at({606, 30}) == 100 + 50 - 37);

    numbers.morale = -5;
    view.government = 1;
    art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    CHECK((*art)->panel->morale.size() == 2);
    view.government = 6;  // the last pair of governments have no morale
    art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    CHECK((*art)->panel->morale.empty());
}

TEST_CASE("colony panel: what is under the pointer", "[ui][colony]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-hover"));
    ui::Assets assets(files);
    const sim::ColonyView view = colony();
    const sim::ColonyPanelView numbers = panel();
    auto art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    using Kind = ui::ColonyHover::Kind;
    const auto name = [&](render::Point at) { return ui::colony_hover_text(**art, ui::colony_hover_at(**art, at)); };
    CHECK(ui::colony_hover_at(**art, {311, 63}) == ui::ColonyHover{Kind::pop, 0, 0});
    CHECK(ui::colony_hover_at(**art, {341, 63}) == ui::ColonyHover{Kind::pop, 3, 0});
    CHECK(ui::colony_hover_at(**art, {500, 63}) == ui::ColonyHover{Kind::pop, 3, 0});  // right of all: the last one
    CHECK(ui::colony_hover_at(**art, {311, 123}).kind == Kind::none);                  // nobody works there
    CHECK(name({311, 93}) == "e598|R0||e557");
    CHECK(name({5, 476}) == "2 of t457");
    CHECK(name({65, 476}) == "1 of t458");
    CHECK(name({297, 164}) == "t" + std::to_string(295 + 41));
    CHECK(name({5, 300}).empty());
    // every building answers at the middle of its cell
    int found = 0;
    for (std::uint8_t a = 0; a < 6; ++a) {
        for (std::uint8_t b = 0; b < 6; ++b) {
            found += (*art)->layout.cell[a][b] != 0 ? 1 : 0;
        }
    }
    CHECK(found > 2);
    ui::Surface still;
    ui::draw_colony_screen(still, **art);
    ui::Surface blinking;
    ui::draw_colony_screen(blinking, **art, {.clock = 30, .hover = {Kind::pop, 0, 0}});
    CHECK(still.pixels().at({310, 62}) == 114);
    CHECK(blinking.pixels().at({310, 62}) != 114);  // darkened in every other phase
}

TEST_CASE("colony layout: the building cell under the pointer", "[ui][colony]") {
    ui::ColonyLayout layout;
    layout.cell[0][0] = 5;
    layout.cell[1][1] = 7;
    // Cell (0, 0) spans the corners (316,492) .. (316,430): middle (316, 461); cell (1, 1): middle (316, 405).
    using Cell = std::pair<std::uint8_t, std::uint8_t>;
    CHECK(ui::building_cell_at(layout, 316, 461) == Cell{0, 0});
    CHECK(ui::building_cell_at(layout, 316, 431) == Cell{0, 0});  // the box reaches 30 up, over the cell behind
    CHECK(ui::building_cell_at(layout, 316, 400) == Cell{1, 1});
    CHECK(ui::building_cell_at(layout, 250, 461) == Cell{0, 0});  // outside the box, on the cell's ground
    CHECK_FALSE(ui::building_cell_at(layout, 100, 461));
    CHECK_FALSE(ui::building_cell_at(layout, 316, 300));
}

TEST_CASE("colony screen: carried colonists are drawn at the pointer, the send button appears", "[ui][colony]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-carried"));
    ui::Assets assets(files);
    sim::ColonyView view = colony();
    view.pops[0].employed = false;
    const sim::ColonyPanelView numbers = panel();
    auto art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    ui::Surface s;
    ui::draw_colony_screen(s, **art, {.carrying = true, .pointer = render::Point{200, 250}});
    CHECK(s.pixels().at({200, 250}) == 50);
    CHECK(s.pixels().at({205, 240}) == 100 + 14);  // the farmer
    CHECK(s.pixels().at({307, 159}) == 85);
    CHECK((*art)->pops.size() == 3);
}

TEST_CASE("colony screen: the pointer chooses what is named, the clock runs with the screen", "[ui][colony]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-clock"));
    ui::Assets assets(files);
    const sim::ColonyView view = colony();
    const sim::ColonyPanelView numbers = panel();
    auto art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    ui::ColonyScreen screen(view, *art);
    openmoo2::test::walk_held(screen);
    ui::Surface s;
    screen.draw(s);
    CHECK(s.pixels().at({9, 24 + 72 + 12}) == 110);
    for (int k = 0; k < ui::ScreenStack::kTicksPerSecond / 2; ++k) {
        (void)screen.tick();
    }
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = {311, 63};
    (void)screen.handle(move);
    screen.draw(s);
    CHECK(s.pixels().at({9, 24 + 72 + 12}) == 111);  // half a second later
    CHECK(s.pixels().at({310, 62}) != 114);
}

namespace {

// A box that stands over the colony screen.
class Box final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "box"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::pop(); }
    void draw(ui::Surface& /*surface*/) override {}
};
// Events for the screen stack: push a box, press the mouse, type a character.
ui::Transition box() {
    return ui::Transition::push(std::make_unique<Box>());
}

// Input events for the screen under test.
ui::InputEvent press(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = button;
    e.pos = at;
    return e;
}
// Input events for the screen under test.
ui::InputEvent typed(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

// A colony screen that writes down what its clicks ask for; picking up takes the colonist off his work.
struct Clicked {
    explicit Clicked(const std::string& folder) : files(test::make_colony_panel_data(folder)), assets(files) {
        numbers.planets[1] = {.present = true, .planet = 4, .colony = 7, .own = true, .population = 1};
        show();
        screen = std::make_unique<ui::ColonyScreen>(
            view, art,
            [this](std::uint16_t) {
                log += "buy ";
                return box();
            },
            [this](std::uint16_t) {
                log += "change ";
                return ui::Transition::stay();
            });
        screen->set_close_handler([this](std::uint16_t) { log += "leave "; });
        screen->set_refresh([this] { return std::exchange(fresh, std::nullopt); });
        screen->set_actions({
            .pick_up =
                [this](std::uint16_t, std::uint8_t k) {
                    log += "pick" + std::to_string(k) + " ";
                    if (view.pops[k].kind == sim::PopKind::native) {
                        return ui::ColonyScreen::Actions::Picked{.next = box()};
                    }
                    view.pops[k].employed = false;
                    show();
                    return ui::ColonyScreen::Actions::Picked{.carrying = true};
                },
            .drop =
                [this](std::uint16_t, std::int8_t job) {
                    log += "drop" + std::to_string(job) + " ";
                    for (sim::PopSight& p : view.pops) {
                        p.employed = true;
                    }
                    show();
                    return ui::Transition::stay();
                },
            .send =
                [this](std::uint16_t, std::optional<std::uint16_t> to) {
                    log += "send" + (to ? std::to_string(*to) : std::string{"-"}) + " ";
                    return box();
                },
            .transport =
                [this](std::uint16_t, render::Point) {
                    log += "choose ";
                    return box();
                },
            .sell =
                [this](std::uint16_t, std::uint8_t building, bool satellite) {
                    log += (satellite ? "satellite" : "sell") + std::to_string(building) + " ";
                    return box();
                },
            .number =
                [this](std::uint16_t, ui::ColonyNumber n) {
                    log += "number" + std::to_string(static_cast<int>(n)) + " ";
                    return box();
                },
            .describe =
                [this](std::uint16_t, std::uint8_t building) {
                    log += "describe" + std::to_string(building) + " ";
                    return box();
                },
            .garrison =
                [this](std::uint16_t) {
                    log += "garrison ";
                    return box();
                },
            .conquered =
                [this](std::uint16_t) {
                    log += "conquered ";
                    return box();
                },
            .leaders =
                [this](std::uint16_t) {
                    log += "leaders ";
                    return ui::Transition::stay();
                },
            .autobuild =
                [this](std::uint16_t, bool on) {
                    log += on ? "auto " : "manual ";
                    return ui::Transition::stay();
                },
            .go_to =
                [this](std::uint16_t, std::uint16_t to) {
                    log += "go" + std::to_string(to) + " ";
                    return ui::Transition::stay();
                },
            .next =
                [this](std::uint16_t, bool forward) {
                    log += forward ? "next " : "previous ";
                    return ui::Transition::stay();
                },
        });
    }
    void show() {
        auto loaded = ui::load_colony_screen_art(assets, view, &numbers);
        REQUIRE(loaded);
        art = *loaded;
        fresh = ui::ColonyScreen::Update{.view = view, .art = art};
    }
    ui::Transition click(render::Point at) { return screen->handle(press(at)); }
    std::string logged() { return std::exchange(log, std::string{}); }

    content::DataFiles files;
    ui::Assets assets;
    sim::ColonyView view = colony();
    sim::ColonyPanelView numbers = panel();
    std::shared_ptr<const ui::ColonyScreenArt> art{};
    std::optional<ui::ColonyScreen::Update> fresh{};
    std::string log{};
    std::unique_ptr<ui::ColonyScreen> screen{};
};

// Places on the colony screen that the clicks of these tests aim at.
constexpr render::Point kFirstFarmer{311, 63};
constexpr render::Point kScientistRow{400, 130};
constexpr render::Point kOtherPlanet{22, 24 + 24 + 14};
constexpr render::Point kAsteroids{22, 24 + 48 + 14};

}  // namespace

TEST_CASE("colony screen: colonists are picked up, put down and sent away", "[ui][colony]") {
    Clicked t("openmoo2-colony-clicks");
    (void)t.click(kScientistRow);  // nobody works there
    CHECK(t.logged().empty());
    (void)t.click(kFirstFarmer);
    CHECK(t.logged() == "pick0 ");
    CHECK(t.screen->carrying());
    CHECK(t.screen->pointer_cursor({0, 0}) == ui::kPointerNone);
    SECTION("a row takes them") {
        (void)t.click(kScientistRow);
        CHECK(t.logged() == "drop2 ");
        CHECK_FALSE(t.screen->carrying());
        CHECK(t.screen->pointer_cursor({0, 0}) == ui::kPointerNormal);
    }
    SECTION("a right click changes nothing") {
        (void)t.screen->handle(press(kScientistRow, ui::MouseButton::right));
        CHECK(t.logged().empty());
        CHECK(t.screen->carrying());
    }
    SECTION("a planet gets them, under the box nobody hangs at the pointer") {
        CHECK(t.click(kOtherPlanet).kind == ui::Transition::Kind::push);
        CHECK(t.logged() == "send7 ");
        CHECK(t.screen->pointer_cursor({0, 0}) == ui::kPointerNormal);
        (void)t.screen->tick();
        CHECK(t.screen->pointer_cursor({0, 0}) == ui::kPointerNone);
        (void)t.click(kAsteroids);
        CHECK(t.logged() == "send- ");
    }
    SECTION("the box with the colonies: CHANGE is not lit until it and the boxes after it are gone") {
        ui::Surface s;
        t.screen->draw(s);
        const render::Point change = t.art->change_button.at;
        const int lit = s.pixels().at(change);
        (void)t.click(t.art->panel->transport_button.at);
        CHECK(t.logged() == "choose ");
        t.screen->draw(s);
        CHECK(s.pixels().at(change) != lit);
        (void)t.screen->tick();
        t.screen->draw(s);
        CHECK(s.pixels().at(change) == lit);
    }
    SECTION("CHANGE puts them back to work first, leaving tells the app") {
        (void)t.click(t.art->change_button.at);
        CHECK(t.logged() == "drop-1 change ");
        CHECK_FALSE(t.screen->carrying());
        (void)t.click(t.art->return_button.at);
        CHECK(t.logged() == "leave ");
    }
}

TEST_CASE("colony screen: the pixel where a colonist's slot ends is still his (#1974)", "[ui][colony]") {
    Clicked t("openmoo2-colony-slot-end");
    // 13 workers stand 190 / 13 = 14 pixels apart: a recorded click at 324 took the first one, and so all of them.
    t.view.pops.assign(13, sim::PopSight{.race = 2, .job = 1, .empire = 2});
    t.show();
    (void)t.screen->tick();
    using Kind = ui::ColonyHover::Kind;
    CHECK(ui::colony_hover_at(*t.art, {324, 107}) == ui::ColonyHover{Kind::pop, 0, 0});
    CHECK(ui::colony_hover_at(*t.art, {325, 107}) == ui::ColonyHover{Kind::pop, 1, 0});
    (void)t.click({324, 107});
    CHECK(t.logged() == "pick0 ");
    (void)t.click(kScientistRow);
    (void)t.logged();
    (void)t.click({325, 107});
    CHECK(t.logged() == "pick1 ");
}

TEST_CASE("colony screen: a native stays where he is", "[ui][colony]") {
    Clicked t("openmoo2-colony-native");
    CHECK(t.click({500, 63}).kind == ui::Transition::Kind::push);
    CHECK(t.logged() == "pick3 ");
    CHECK_FALSE(t.screen->carrying());
}

TEST_CASE("colony screen: the way to the other colonies, the leaders and the buildings", "[ui][colony]") {
    Clicked t("openmoo2-colony-ways");
    (void)t.click(kOtherPlanet);
    CHECK(t.logged() == "leave go7 ");
    (void)t.click(kAsteroids);
    (void)t.click({22, 24 + 72 + 14});  // this colony
    CHECK(t.logged().empty());
    (void)t.screen->handle(typed('<'));
    (void)t.screen->handle(typed('>'));
    CHECK(t.logged() == "leave next leave previous ");
    (void)t.screen->handle(typed('b'));
    (void)t.screen->handle(typed('c'));
    (void)t.screen->handle(typed('a'));
    CHECK(t.logged() == "buy auto ");
    (void)t.click(t.art->leaders_button.at);
    CHECK(t.logged() == "leave leaders ");
    (void)t.click({297, 164});
    CHECK(t.logged() == "satellite41 ");
    // Only the two buildings of the grid are for sale, not the houses between them.
    for (std::int32_t y = 200; y < 440; y += 4) {
        for (std::int32_t x = 20; x < 520; x += 4) {
            (void)t.click({x, y});
        }
    }
    const std::string sold = t.logged();
    CHECK(sold.find("sell1 ") != std::string::npos);
    CHECK(sold.find("sell5 ") != std::string::npos);
    std::string rest = sold;
    for (const std::string_view known : {"sell1 ", "sell5 ", "satellite41 "}) {
        for (std::size_t at = rest.find(known); at != std::string::npos; at = rest.find(known)) {
            rest.erase(at, known.size());
        }
    }
    CHECK(rest.empty());
}

TEST_CASE("colony screen: the boxes that explain", "[ui][colony]") {
    Clicked t("openmoo2-colony-boxes");
    for (const render::Point at : {render::Point{310, 32}, {128, 61}, {301, 62}, {200, 121}, {128, 151}}) {
        (void)t.click(at);
    }
    CHECK(t.logged() == "number0 number1 number2 number3 number4 ");
    REQUIRE_FALSE(t.art->panel->garrison.empty());
    const render::Rect troops = t.art->panel->garrison.front().field();
    (void)t.click({troops.x, troops.y});
    CHECK(t.logged() == "garrison ");
    // A right click describes the two buildings and the satellite; the houses have no description.
    std::set<std::string> described;
    for (std::int32_t y = 160; y < 440; y += 4) {
        for (std::int32_t x = 20; x < 520; x += 4) {
            (void)t.screen->handle(press({x, y}, ui::MouseButton::right));
            described.insert(t.logged());
        }
    }
    CHECK(described == std::set<std::string>{"", "describe1 ", "describe41 ", "describe5 "});
    // The title asks about the conquered people only while they are killed.
    t.numbers.settled = false;
    t.show();
    (void)t.click({320, 19});
    CHECK(t.logged() == "conquered ");
    t.numbers.settled = true;
    t.show();
    (void)t.click({320, 19});
    CHECK(t.logged().empty());
}

TEST_CASE("colony screen: Enter leaves, or clicks at the pointer as in the original", "[ui][colony]") {
    Clicked t("openmoo2-colony-enter");
    ui::InputEvent enter;
    enter.type = ui::InputEvent::Type::key_down;
    enter.key = ui::Key::enter;
    t.screen->set_enter_clicks(true);
    CHECK(t.screen->handle(enter).kind == ui::Transition::Kind::stay);  // the pointer is nowhere yet
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = {200, 40};
    (void)t.screen->handle(move);
    CHECK(t.screen->handle(enter).kind == ui::Transition::Kind::push);
    CHECK(t.logged() == "number1 ");
    t.screen->set_enter_clicks(false);
    CHECK(t.screen->handle(enter).kind == ui::Transition::Kind::pop);
    CHECK(t.logged() == "leave ");
}

TEST_CASE("colony send box: opens at the end, scrolls and gives the chosen colony", "[ui][colony]") {
    Clicked t("openmoo2-colony-send");
    std::vector<ui::SendRow> rows;
    for (std::uint16_t c = 0; c < 9; ++c) {
        rows.push_back({.colony = c, .name = "C", .pops = {pop(0, 1)}});
    }
    const auto art = ui::load_colony_send_art(t.assets, rows, t.art->panel);
    REQUIRE(art);
    std::optional<std::uint16_t> chosen;
    bool answer = false;
    ui::ColonySendBox send(*art, rows, [&](std::uint16_t c) {
        chosen = c;
        return answer ? box() : ui::Transition::stay();
    });
    openmoo2::test::walk_held(send);
    CHECK(send.first() == 3);
    ui::Surface s;
    send.draw(s);
    (void)send.handle(press(ui::kSendUpAt));
    CHECK(send.first() == 2);
    (void)send.handle(press(ui::kSendDownAt));
    (void)send.handle(press(ui::kSendDownAt));
    CHECK(send.first() == 3);
    (void)send.handle(press({ui::kSendTrack.x, ui::kSendTrack.y}));
    CHECK(send.first() == 0);
    ui::InputEvent drag = press({ui::kSendTrack.x, 239});
    drag.type = ui::InputEvent::Type::mouse_move;
    (void)send.handle(drag);
    CHECK(send.first() == 3);
    drag.pos.y = 215;  // (239 - 215) * 9 / 164 = 1 row below the window
    (void)send.handle(drag);
    CHECK(send.first() == 2);
    drag.pos = {ui::kSendTrack.x, ui::kSendTrack.y};
    (void)send.handle(drag);
    CHECK(send.first() == 0);
    const render::Point third{ui::kSendRowField.x, ui::kSendRowField.y + 2 * ui::kSendRowPitch};
    CHECK(send.handle(press(third)).kind == ui::Transition::Kind::pop);  // nothing to say: the box just closes
    CHECK(chosen == 2);
    answer = true;
    CHECK(send.handle(press(third)).kind == ui::Transition::Kind::replace);
    chosen.reset();
    CHECK(send.handle(press(ui::kSendCancelAt)).kind == ui::Transition::Kind::pop);
    CHECK_FALSE(chosen);
}

TEST_CASE("wide colony: every click reaches the part that is drawn there", "[ui][colony][wide]") {
    for (const std::int32_t w : {704, 854, 1066, 1280}) {
        CAPTURE(w);
        Clicked t("openmoo2-colony-wide-clicks");
        t.screen->set_canvas_width(w);
        REQUIRE(t.screen->wide());
        const ui::ColonyPlaces p = t.screen->places();
        REQUIRE(p == ui::ColonyPlaces::for_width(w));
        const auto at = [&](render::Point from, std::int32_t by) {
            (void)t.click({from.x + by, from.y});
            return t.logged();
        };
        // Both ends of the fields that get wider.
        CHECK(at({310, 40}, p.colonists_x()) == "number0 ");
        CHECK(at({510, 40}, p.right_x()) == "number0 ");
        CHECK(at({128, 40}, p.production_x()) == "number1 ");
        CHECK(at({301, 130}, p.colonists_x()) == "number4 ");
        CHECK(at({ui::kColonyBuyField.x, ui::kColonyBuyField.y}, p.right_x()) == "buy ");
        CHECK(at(ui::kChangeButtonAt, p.right_x()) == "change ");
        CHECK(at({ui::kAutobuildField.x, ui::kAutobuildField.y}, p.right_x()) == "auto ");
        CHECK(at(ui::kLeadersButtonAt, p.right_x()) == "leave leaders ");
        (void)t.screen->handle(typed('a'));
        CHECK(t.logged() == "auto ");
        // A planet of the system at the left edge, the ground in the middle.
        const render::Rect planet = t.art->panel->planet_field[1];
        CHECK(at({planet.x, planet.y}, 0) == "leave go7 ");
        for (std::int32_t y = 200; y < 480; y += 20) {
            for (std::int32_t x = 0; x < 640; x += 20) {
                const auto cell = ui::building_cell_at(t.art->layout, x, y);
                const std::uint8_t id = cell ? t.art->layout.cell[cell->first][cell->second] : 0;
                if (id == 1 || id == 5) {
                    (void)t.screen->handle(press({x + p.landscape_x(), y}, ui::MouseButton::right));
                    REQUIRE(t.logged() == "describe" + std::to_string(id) + " ");
                }
            }
        }
        // Colonists: picked up from the first place, put down at the far end of a row.
        (void)t.click({kFirstFarmer.x + p.colonists_x(), kFirstFarmer.y});
        CHECK(t.logged().starts_with("pick"));
        REQUIRE(t.screen->carrying());
        (void)t.click({509 + p.right_x(), kScientistRow.y});
        CHECK(t.logged() == "drop2 ");
        CHECK(t.click({560 + p.right_x(), 464}).kind == ui::Transition::Kind::pop);
    }
}

TEST_CASE("wide colony: the parts are drawn at their places, the rows use their full step", "[ui][colony][wide]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-wide-drawn"));
    ui::Assets assets(files);
    sim::ColonyView view = colony();
    view.pops.assign(9, pop(0, 0));
    view.production[2] = {.total = 9, .spent = 0, .net = 0};
    const sim::ColonyPanelView numbers = panel();
    const auto art = ui::load_colony_screen_art(assets, view, &numbers);
    REQUIRE(art);
    for (const std::int32_t w : {704, 854, 1066, 1280}) {
        CAPTURE(w);
        ui::ColonyScreen screen(view, *art);
        screen.set_canvas_width(w);
        const ui::ColonyPlaces& p = screen.places();
        ui::Surface s;
        s.set_width(w);
        screen.draw(s);
        const auto& px = s.pixels();
        const std::int32_t pop_step = std::min(30, (190 + p.colonists) / 9);
        for (std::int32_t k = 0; k < 9; ++k) {
            CHECK(px.at({310 + p.colonists_x() + pop_step * k, 62}) == 114);
        }
        CHECK(px.at({128 + p.production_x() + std::min(20, (167 + p.production) / 9) * 8, 124}) == 42);
        CHECK(px.at({ui::kChangeButtonAt.x + p.right_x(), ui::kChangeButtonAt.y}) == 82);
        CHECK(px.at({ui::kReturnButtonAt.x + p.right_x(), ui::kReturnButtonAt.y}) == 83);
        CHECK(px.at({w - 1, 0}) == 80);  // the frame reaches both edges
        // The pointer over the last colonist names him.
        const auto hover = [&](render::Point at) {
            ui::ColonyScreenArt placed = **art;
            ui::place_colony_art(placed, p);
            return ui::colony_hover_at(placed, at);
        };
        CHECK(hover({310 + p.colonists_x() + pop_step * 8, 63}).kind == ui::ColonyHover::Kind::pop);
        CHECK(hover({310 + p.colonists_x() - 1, 63}).kind == ui::ColonyHover::Kind::none);
        // Back at 640 columns it is the original's picture again.
        screen.set_canvas_width(640);
        ui::Surface back;
        screen.draw(back);
        ui::Surface original;
        ui::draw_colony_screen(original, **art);
        CHECK(std::ranges::equal(back.pixels().pixels(), original.pixels().pixels()));
    }
}

TEST_CASE("wide colony: the box with the colonies stands in the middle, the colonists hang anywhere",
          "[ui][colony][wide]") {
    Clicked t("openmoo2-colony-wide-send");
    const std::vector<ui::SendRow> rows{{.colony = 4, .name = "C", .pops = {pop(0, 1)}}};
    (void)t.click(kFirstFarmer);
    REQUIRE(t.screen->carrying());
    const auto art = ui::load_colony_send_art(t.assets, rows, t.art->panel);
    REQUIRE(art);
    for (const std::int32_t w : {704, 854, 1066, 1280}) {
        CAPTURE(w);
        std::optional<std::uint16_t> chosen;
        ui::ColonySendBox send(*art, rows, [&](std::uint16_t c) {
            chosen = c;
            return ui::Transition::stay();
        });
        send.set_canvas_width(w);
        const std::int32_t left = ui::ColonyPlaces::for_width(w).send_box_x();
        ui::InputEvent move;
        move.type = ui::InputEvent::Type::mouse_move;
        move.pos = {w - 3, 300};
        (void)send.handle(move);
        ui::Surface s;
        s.set_width(w);
        send.draw(s);
        CHECK(s.pixels().at({w - 3, 300}) == 50);  // the mark of the carried colonists at the canvas' edge
        CHECK(send.help().record_at({left + 400, 295}) == ui::help::colony_send().record_at({400, 295}));
        (void)send.handle(press({left + ui::kSendRowField.x, ui::kSendRowField.y}));
        CHECK(chosen == 4);
        CHECK(send.handle(press({left + ui::kSendCancelAt.x, ui::kSendCancelAt.y})).kind == ui::Transition::Kind::pop);
    }
}

// A case for each width and number of rows (#2337): `Part` 0 to 5 are the rows of test::kMoreRows at 640 wide, 6 to 11
// those at 960.
TEMPLATE_TEST_CASE_SIG("tall colony: every point answers as at 480 rows, below the panel moved down",
                       "[ui][colony][tall]", ((int Part), Part), 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11) {
    static_assert(test::kMoreRows.size() == 6);  // another number of rows needs another list of parts above
    const std::int32_t w = Part < 6 ? 640 : 960;
    const std::int32_t rows = test::kMoreRows[static_cast<std::size_t>(Part % 6)];
    CAPTURE(w, rows);
    Clicked low("openmoo2-colony-tall-low");
    Clicked high("openmoo2-colony-tall-high");
    low.screen->set_canvas({w, 480});
    high.screen->set_canvas({w, 480 + rows});
    REQUIRE(high.screen->canvas_height() == 480 + rows);
    const auto same_at = [&](render::Point at) {
        const render::Point there{at.x, at.y < 160 ? at.y : at.y + rows};
        bool same = low.screen->help().record_at(at) == high.screen->help().record_at(there);
        for (const ui::MouseButton button : {ui::MouseButton::left, ui::MouseButton::right}) {
            (void)low.screen->handle(press(at, button));
            (void)high.screen->handle(press(there, button));
            same = same && low.logged() == high.logged();
            if (low.screen->carrying()) {  // put down again
                (void)low.click({kScientistRow.x + low.screen->places().colonists_x(), kScientistRow.y});
                (void)high.click({kScientistRow.x + high.screen->places().colonists_x(), kScientistRow.y});
                same = same && !high.screen->carrying() && low.logged() == high.logged();
            }
        }
        return same;
    };
    int wrong = 0;
    for (std::int32_t y = 0; y < 480; y += 9) {
        for (std::int32_t x = 1; x < w; x += 13) {
            wrong += same_at({x, y}) ? 0 : 1;
        }
    }
    CHECK(wrong == 0);
    // The corners of the buttons at the bottom.
    const std::int32_t right = high.screen->places().right_x();
    CHECK(high.click({ui::kReturnButtonAt.x + right, ui::kReturnButtonAt.y + rows}).kind == ui::Transition::Kind::pop);
    (void)high.logged();
    (void)high.click({ui::kReturnButtonAt.x + right, ui::kReturnButtonAt.y});
    CHECK(high.logged() != "leave ");
}

TEST_CASE("tall colony: panel at the top, landscape at the bottom, sky between them", "[ui][colony][tall]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-tall-drawn"));
    ui::Assets assets(files);
    const sim::ColonyView view = colony();
    sim::ColonyPanelView numbers = panel();
    for (const std::int16_t officer : {std::int16_t{-1}, std::int16_t{1}}) {
        numbers.officer = officer;
        const auto art = ui::load_colony_screen_art(assets, view, &numbers);
        REQUIRE(art);
        for (const std::int32_t w : {640, 960}) {
            ui::ColonyScreen low(view, *art);
            low.set_canvas({w, 480});
            ui::Surface a;
            a.set_size({w, 480});
            low.draw(a);
            for (const std::int32_t rows : test::kMoreRows) {
                CAPTURE(w, rows, officer);
                ui::ColonyScreen high(view, *art);
                high.set_canvas({w, 480 + rows});
                ui::Surface b;
                b.set_size({w, 480 + rows});
                high.draw(b);
                CHECK(test::differing(a, b, 240, 480, rows) == 0);
                // The panel's holes show the sky, another part of it here: compared without one.
                auto bare = std::make_shared<ui::ColonyScreenArt>(**art);
                bare->stars = nullptr;
                bare->backdrop = nullptr;
                ui::ColonyScreen low_bare(view, bare);
                ui::ColonyScreen high_bare(view, bare);
                low_bare.set_canvas({w, 480});
                high_bare.set_canvas({w, 480 + rows});
                ui::Surface c;
                c.set_size({w, 480});
                low_bare.draw(c);
                high_bare.draw(b);
                CHECK(test::differing(c, b, 0, 150, 0) == 0);
            }
        }
    }
    test::check_height_change([&] {
        const auto art = ui::load_colony_screen_art(assets, view, &numbers);
        return std::make_unique<ui::ColonyScreen>(view, *art);
    });
}

TEST_CASE("tall colony: the garrison box stands above the garrison, the box with the colonies at the top",
          "[ui][colony][tall]") {
    for (const std::int32_t rows : test::kMoreRows) {
        CAPTURE(rows);
        // In a picture that is larger than the screen can get too.
        for (const render::Size picture : {render::Size{960, 480 + rows}, render::Size{1280, 900}}) {
            const render::Size own{std::min(picture.w, ui::kLandscapeLargest.w),
                                   std::min(picture.h, ui::kLandscapeLargest.h)};
            const ui::ColonyPlaces p = ui::ColonyPlaces::for_canvas(own);
            const std::int32_t top = ui::frame_top(picture.h, p.garrison_box_shift().y);
            CHECK(top + 480 == (picture.h - own.h) / 2 + own.h);
            CHECK(ui::frame_left(picture.w, p.garrison_box_shift().x) == 0);
        }
    }
    Clicked t("openmoo2-colony-tall-send");
    const std::vector<ui::SendRow> rows{{.colony = 4, .name = "C", .pops = {pop(0, 1)}}};
    const auto art = ui::load_colony_send_art(t.assets, rows, t.art->panel);
    REQUIRE(art);
    ui::ColonySendBox send(*art, rows, nullptr);
    CHECK(send.largest_canvas() == t.screen->largest_canvas());  // both have the same frame in every picture
}

TEST_CASE("colony panel: the smallest planets of three climates have each other's pictures in the file (#862)",
          "[ui][colony]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-panel-tiny"));
    ui::Assets assets(files);
    const sim::ColonyView view = colony();
    // The picture of climate and size in the system list: the made-up pictures are one colour each, 40 + their number.
    const auto picture = [&](std::uint8_t climate, std::uint8_t size, bool sorted) {
        sim::ColonyPanelView numbers = panel();
        numbers.tiny_planets_sorted = sorted;
        numbers.planets[0] = {.present = true, .planet = 1, .planet_type = climate, .size = size};
        auto art = ui::load_colony_screen_art(assets, view, &numbers);
        REQUIRE(art);
        ui::Surface s;
        ui::draw_colony_screen(s, **art);
        return s.pixels().at({22, 24 + 14}) - 40;
    };
    CHECK(picture(0, 0, false) == 11);
    CHECK(picture(1, 0, false) == 16);
    CHECK(picture(2, 0, false) == 21);
    CHECK(picture(0, 0, true) == 21);
    CHECK(picture(1, 0, true) == 11);
    CHECK(picture(2, 0, true) == 16);
    CHECK(picture(3, 0, true) == 26);
    CHECK(picture(0, 1, true) == 12);
}

TEST_CASE("lost press: box that sends colonists (#1507)", "[ui][lost-press]") {
    content::DataFiles files(test::make_colony_panel_data("openmoo2-colony-lost"));
    ui::Assets assets(files);
    const sim::ColonyPanelView numbers = panel();
    const auto screen = ui::load_colony_screen_art(assets, colony(), &numbers);
    REQUIRE(screen);
    std::vector<ui::SendRow> rows;
    for (std::uint16_t c = 0; c < 9; ++c) {
        rows.push_back({.colony = c, .name = "C", .pops = {pop(0, 1)}});
    }
    const auto art = ui::load_colony_send_art(assets, rows, (*screen)->panel);
    REQUIRE(art);
    int acts = 0;
    lost_press::check<ui::ColonySendBox>(
        [&] {
            return std::make_unique<ui::ColonySendBox>(*art, rows, [&acts](std::uint16_t) {
                ++acts;
                return ui::Transition::stay();
            });
        },
        {.acts = [&acts] { return acts; }});
}

TEST_CASE("colony send box: Classic's has no key, the Remake scrolls and leaves it with keys (#1560)",
          "[ui][colony][classic]") {
    using ui::Key;
    Clicked t("openmoo2-colony-send-keys");
    std::vector<ui::SendRow> rows;
    for (std::uint16_t c = 0; c < 9; ++c) {
        rows.push_back({.colony = c, .name = "C", .pops = {pop(0, 1)}});
    }
    const auto art = ui::load_colony_send_art(t.assets, rows, t.art->panel);
    REQUIRE(art);
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        auto made = std::make_unique<ui::ColonySendBox>(*art, rows, nullptr);
        const auto& send = *made;
        test::KeyWalk walk(std::move(made), classic);
        const std::size_t first = send.first();
        walk.press({Key::up, Key::up});  // the first key only shows the mark
        CHECK(send.first() == (classic ? first : first - 1));
        walk.press({Key::escape});
        CHECK(walk.stack.finished() == !classic);
    }
}

TEST_CASE("colony screen: AUTO BUILD has another letter in Classic with Spanish and Italian data (#1560)",
          "[ui][colony][classic]") {
    Clicked t("openmoo2-colony-auto-letter");
    CHECK(t.art->auto_build_key == 'a');
    auto spanish = std::make_shared<ui::ColonyScreenArt>(*t.art);
    spanish->auto_build_key = 'u';
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        int pressed = 0;
        auto screen = std::make_unique<ui::ColonyScreen>(t.view, spanish, nullptr, nullptr);
        screen->set_enter_clicks(classic);
        screen->set_actions({.autobuild = [&pressed](std::uint16_t, bool) {
            ++pressed;
            return ui::Transition::stay();
        }});
        test::KeyWalk walk(std::move(screen), classic);
        walk.letter('a');
        CHECK(pressed == (classic ? 0 : 1));
        walk.letter('u');
        CHECK(pressed == 1);
    }
}

namespace {

// Every place of the window as the mouse would press it: what each of them does.
std::set<std::string> pressed_everywhere(Clicked& t, const ui::MarkFields& fields) {
    std::set<std::string> out;
    for (const render::Rect& r : fields.places) {
        INFO("place " << r.x << "," << r.y << " " << r.w << " x " << r.h);
        const render::Point middle{r.x + r.w / 2, r.y + r.h / 2};
        (void)t.click(middle);
        std::string did = t.logged();
        if (t.screen->carrying()) {
            (void)t.click(kScientistRow);
            (void)t.logged();
            for (sim::PopSight& p : t.view.pops) {
                p.employed = true;
            }
            t.show();
        }
        CHECK_FALSE(did.empty());  // a place without an effect is none
        out.insert(did);
    }
    return out;
}

}  // namespace

TEST_CASE("colony with keys: every place does something, everything a click does has a place (#1788)",
          "[ui][colony][mark]") {
    Clicked t("openmoo2-colony-key-places");
    ui::Surface s;
    t.screen->draw(s);  // takes the pictures
    const ui::MarkFields fields = t.screen->mark_fields();
    CHECK(test::arrows_reach_all(fields));
    CHECK(pressed_everywhere(t, fields) ==
          std::set<std::string>{"leave go7 ", "number0 ", "number1 ", "number2 ", "number3 ", "number4 ", "pick0 ",
                                "pick1 ", "pick2 ", "pick3 ", "auto ", "change ", "buy ", "satellite41 ", "sell1 ",
                                "sell5 ", "garrison ", "leave leaders ", "leave "});
}

TEST_CASE("colony with keys: a colonist is taken up, carried to another job, put down or put back (#1788)",
          "[ui][colony][mark]") {
    using ui::Key;
    Clicked t("openmoo2-colony-keys");
    const ui::ColonyScreen& colony = *t.screen;
    test::KeyWalk walk(std::move(t.screen));
    ui::Surface s;
    walk.stack.draw(s);
    walk.press({Key::down});  // shows the mark on the first colonist
    CHECK(t.logged().empty());
    walk.press({Key::enter});
    CHECK(t.logged() == "pick0 ");
    REQUIRE(colony.carrying());
    const ui::MarkFields rows = colony.mark_fields();
    CHECK(test::arrows_reach_all(rows));
    CHECK(walk.stack.marked_place() == rows.places.at(0));  // the row he came from
    SECTION("to the scientists") {
        walk.press({Key::down, Key::down, Key::enter});
        CHECK(t.logged() == "drop2 ");
        CHECK_FALSE(colony.carrying());
        CHECK(walk.stack.marked_place());
    }
    SECTION("a quick second press does not put him down") {
        walk.press_quickly(Key::enter);
        CHECK(t.logged().empty());
        CHECK(colony.carrying());
    }
    SECTION("Escape puts him back, the next one leaves") {
        walk.press({Key::escape});
        CHECK(t.logged() == "drop-1 ");
        CHECK_FALSE(colony.carrying());
        CHECK(walk.stack.size() == 1);
        walk.press({Key::escape});
        CHECK(t.logged() == "leave ");
        CHECK(walk.stack.finished());
    }
    SECTION("to the other colony of the system") {
        walk.choose(3);
        CHECK(t.logged() == "send7 ");
    }
}

TEST_CASE("colony with keys: Shift + Enter describes a building, Classic knows none of it (#1788)",
          "[ui][colony][mark][classic]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Clicked t("openmoo2-colony-key-classic");
        t.screen->set_enter_clicks(classic);
        const ui::ColonyScreen& colony = *t.screen;
        test::KeyWalk walk(std::move(t.screen), classic);
        ui::Surface s;
        walk.stack.draw(s);
        if (classic) {
            walk.point({5, 470});
            for (const Key k : {Key::tab, Key::down, Key::right, Key::space, Key::page_down, Key::home}) {
                walk.press_quickly(k);
            }
            walk.explain();
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(t.logged().empty());
            CHECK_FALSE(colony.carrying());
            continue;
        }
        std::set<std::string> described;
        const std::size_t count = colony.mark_fields().places.size();
        for (std::size_t i = 0; i < count; ++i) {
            walk.go_to(i);
            walk.explain();
            described.insert(t.logged());
            if (walk.stack.size() > 1) {
                walk.press({Key::escape});
            }
        }
        CHECK(described == std::set<std::string>{"", "describe1 ", "describe5 ", "describe41 "});
    }
}

TEST_CASE("box that sends colonists with keys: the list scrolls with the mark (#1788)", "[ui][colony][mark]") {
    using ui::Key;
    Clicked t("openmoo2-colony-send-mark");
    std::vector<ui::SendRow> rows;
    for (std::uint16_t c = 0; c < 9; ++c) {
        rows.push_back({.colony = c, .name = "C", .pops = {pop(0, 1)}});
    }
    const auto art = ui::load_colony_send_art(t.assets, rows, t.art->panel);
    REQUIRE(art);
    std::optional<std::uint16_t> chosen;
    const auto open = [&](bool classic) {
        return std::make_unique<test::KeyWalk>(std::make_unique<ui::ColonySendBox>(*art, rows,
                                                                                   [&chosen](std::uint16_t c) {
                                                                                       chosen = c;
                                                                                       return ui::Transition::stay();
                                                                                   }),
                                               classic);
    };
    auto walk = open(false);
    const auto& send = dynamic_cast<const ui::ColonySendBox&>(*walk->stack.top());
    walk->press({Key::home});
    CHECK(send.first() == 0);
    CHECK(send.marked_name() == std::int64_t{0});
    CHECK(test::arrows_reach_all(send.mark_fields()));
    for (int n = 0; n < 7; ++n) {
        walk->press({Key::down});
    }
    CHECK(send.first() == 2);
    CHECK(send.marked_name() == std::int64_t{7});
    walk->press({Key::end});
    CHECK(send.marked_name() == std::int64_t{8});
    walk->press({Key::up, Key::enter});
    CHECK(chosen == 7);
    CHECK(walk->stack.finished());
    chosen.reset();
    walk = open(true);
    walk->press_quickly(Key::down);
    walk->press_quickly(Key::space);
    CHECK_FALSE(walk->stack.marked_place());
    CHECK_FALSE(chosen);
}

TEST_CASE("colony with keys: a building under the portrait of the officer is marked beside it (#1788)",
          "[ui][colony][mark]") {
    Clicked t("openmoo2-colony-key-officer");
    ui::ColonyLayout layout = t.art->layout;
    for (auto& column : layout.cell) {
        column.fill(0);
    }
    layout.cell[4][0] = 5;
    layout.roads.clear();
    t.view.officer_assigned = true;
    auto loaded = ui::load_colony_screen_art(t.assets, t.view, &t.numbers, &layout);
    REQUIRE(loaded);
    t.fresh = ui::ColonyScreen::Update{.view = t.view, .art = *loaded};
    ui::Surface s;
    t.screen->draw(s);
    std::set<std::string> did;
    for (const render::Rect& r : t.screen->mark_fields().places) {
        (void)t.click({r.x + r.w / 2, r.y + r.h / 2});
        did.insert(t.logged());
        if (t.screen->carrying()) {
            (void)t.click(kScientistRow);
            (void)t.logged();
            t.fresh = ui::ColonyScreen::Update{.view = t.view, .art = *loaded};
        }
    }
    CHECK(did.contains("sell5 "));
    CHECK(did.contains("leave leaders "));
}

// Seen in the original on 2026-12-29 (#2437): from a colonist onto RETURN only RETURN counts.
TEST_CASE("colony screen: Classic's clicks count when the button is let go", "[ui][colony][classic][clicks]") {
    int folder = 0;
    const auto open = [&folder](ui::ScreenStack& stack) {
        const auto t = std::make_shared<Clicked>("openmoo2-colony-parts-" + std::to_string(++folder));
        stack.push(std::move(t->screen));
        return [t] { return t->log; };
    };
    const auto places = [] {
        const Clicked t("openmoo2-colony-parts");
        return t.screen->colonist_places();
    }();
    REQUIRE_FALSE(places.empty());
    const render::Point man{places[0].x + 5, places[0].y + 5};
    test::counts_at_release("colonist", open, man, {5, 300});
    ui::ScreenStack stack;
    stack.set_original_keys([] { return true; });
    const auto log = open(stack);
    constexpr render::Point kReturn{560, 464};
    test::mouse_part(stack, test::MouseType::mouse_down, man);
    test::mouse_part(stack, test::MouseType::mouse_move, kReturn);
    test::mouse_part(stack, test::MouseType::mouse_up, kReturn);
    CHECK(log() == "leave ");
}

TEST_CASE("colony send box: Classic sends when the button is let go", "[ui][colony][classic][clicks]") {
    Clicked t("openmoo2-colony-send-parts");
    std::vector<ui::SendRow> rows;
    for (std::uint16_t c = 0; c < 4; ++c) {
        rows.push_back({.colony = c, .name = "C", .pops = {pop(0, 1)}});
    }
    const auto art = ui::load_colony_send_art(t.assets, rows, t.art->panel);
    REQUIRE(art);
    test::counts_at_release("row",
                            [&](ui::ScreenStack& stack) {
                                const auto log = std::make_shared<std::string>();
                                stack.push(std::make_unique<Box>());
                                stack.push(std::make_unique<ui::ColonySendBox>(*art, rows, [log](std::uint16_t colony) {
                                    *log += std::to_string(colony) + " ";
                                    return ui::Transition::stay();
                                }));
                                return [log] { return *log; };
                            },
                            {200, 65}, {100, 300});
}

// By the kind of its field; not looked at (#2437).
TEST_CASE("colony send box: Classic's bar takes a held button", "[ui][colony][classic][clicks]") {
    Clicked t("openmoo2-colony-send-bar");
    std::vector<ui::SendRow> rows;
    for (std::uint16_t c = 0; c < 12; ++c) {
        rows.push_back({.colony = c, .name = "C", .pops = {pop(0, 1)}});
    }
    const auto art = ui::load_colony_send_art(t.assets, rows, t.art->panel);
    REQUIRE(art);
    test::bar_takes_hold("bar",
                         [&](ui::ScreenStack& stack) {
                             stack.push(std::make_unique<Box>());
                             auto made = std::make_unique<ui::ColonySendBox>(
                                 *art, rows, [](std::uint16_t) { return ui::Transition::stay(); });
                             const ui::ColonySendBox& s = *made;
                             stack.push(std::move(made));
                             return [&s] { return std::to_string(s.first()); };
                         },
                         {100, 300}, {ui::kSendBarField.x + 5, ui::kSendBarField.y + 3});
}

TEST_CASE("wide colony: the garrison box goes with the garrison when the window changes its size (#2574)",
          "[ui][colony][wide][tall]") {
    Clicked t("openmoo2-colony-garrison-size");
    REQUIRE_FALSE(t.art->panel->garrison.empty());
    const render::Rect troops = t.art->panel->garrison.front().field();
    const ui::Transition opened = t.click({troops.x, troops.y});
    REQUIRE(t.logged() == "garrison ");
    REQUIRE(opened.next);
    ui::Screen& box = *opened.next;
    const render::Size most = t.screen->largest_canvas();
    for (const render::Size size : {render::Size{640, 480}, render::Size{1280, 540}, render::Size{854, 480},
                                    render::Size{1138, 480}, render::Size{2560, 1080}, render::Size{640, 480}}) {
        CAPTURE(size.w, size.h);
        box.set_canvas(size);
        // Where a box stands that is opened at this size.
        const render::Point shift =
            ui::ColonyPlaces::for_canvas({std::min(size.w, most.w), std::min(size.h, most.h)}).garrison_box_shift();
        CHECK(box.frame_x() == ui::frame_left(size.w, shift.x));
        CHECK(box.frame_y() == ui::frame_top(size.h, shift.y));
    }
}
