// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The two own pages of the information screen (#2416): the menu with and without them, scales and places of the curves,
// pointer and keys. Pictures and texts made by hand.
#include "openmoo2/ui/info_own_pages.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "../../src/ui/src/info_draw.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "openmoo2/ui/info_codex.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/wide_lists.hpp"

using namespace openmoo2;
using ui::InfoPage;
using ui::Key;

namespace {

ui::InfoSprite picture(std::int32_t w, std::int32_t h) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    return s;
}
std::shared_ptr<const ui::InfoArt> hand_made_art() {
    auto art = std::make_shared<ui::InfoArt>();
    for (auto& button : art->page_buttons) {
        button = {picture(160, 24), picture(160, 24)};
    }
    return art;
}

std::vector<sim::TurnNumbers> turns(int count, int first = 0) {
    std::vector<sim::TurnNumbers> out;
    for (int t = first; t < first + count; ++t) {
        out.push_back({.turn = t, .income = t - 20, .production = 3 * t, .food = -1});
    }
    return out;
}
std::shared_ptr<const ui::OwnPages> pages(int count) {
    auto out = std::make_shared<ui::OwnPages>();
    out->turns = turns(count);
    return out;
}

std::unique_ptr<ui::InfoScreen> screen_on(std::size_t page, const std::shared_ptr<const ui::OwnPages>& own) {
    sim::InfoView view;
    view.page = page;
    view.graphs = {true, true, true, true};
    auto out = std::make_unique<ui::InfoScreen>(view, hand_made_art());
    if (own) {
        out->set_own_pages(own);
    }
    return out;
}
ui::InputEvent at(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    return e;
}
ui::InputEvent click(std::int32_t x, std::int32_t y) {
    return at(ui::InputEvent::Type::mouse_down, x, y);
}

constexpr std::array<std::int32_t, sim::kInfoPages> kPlaceY{63, 90, 115, 141, 167};

}  // namespace

TEST_CASE("information screen: a page that is not in the menu opens the one of its place (#2416)", "[ui][info]") {
    const ui::InfoMenu classic = ui::info_menu(false);
    const ui::InfoMenu remake = ui::info_menu(true);
    for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
        CHECK(classic.at(p).first == static_cast<InfoPage>(p));
        CHECK_FALSE(classic.at(p).second);
        // Every page of a place counts itself to it, whatever the menu of the Remake holds.
        CHECK(ui::info_place(remake.at(p).first) == p);
        CHECK((!remake.at(p).second || ui::info_place(*remake.at(p).second) == p));
    }
    CHECK(remake[1].has(InfoPage::over_time));
    CHECK(remake[4].has(InfoPage::game_wars));
    CHECK(ui::page_in_menu(classic, InfoPage::over_time) == InfoPage::technology);
    CHECK(ui::page_in_menu(classic, InfoPage::game_wars) == InfoPage::reference);
    CHECK(ui::page_in_menu(remake, InfoPage::game_wars) == InfoPage::game_wars);
    // The two lists are in the encyclopedia (#2415): what a save keeps leads to the new pages.
    CHECK_FALSE(remake[1].has(InfoPage::technology));
    CHECK_FALSE(remake[4].has(InfoPage::reference));
    CHECK(ui::page_in_menu(remake, InfoPage::technology) == InfoPage::over_time);
    CHECK(ui::page_in_menu(remake, InfoPage::reference) == InfoPage::game_wars);
    CHECK(ui::page_in_menu(remake, InfoPage::races) == InfoPage::races);
    // With the encyclopedia switched off nothing is lost: both stay beside the new pages.
    const ui::InfoMenu without = ui::info_menu(true, false);
    CHECK(without[1].first == InfoPage::technology);
    CHECK(without[1].has(InfoPage::over_time));
    CHECK(without[4].first == InfoPage::reference);
    CHECK(without[4].has(InfoPage::game_wars));
    // Classic never asks for the encyclopedia.
    for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
        CHECK(ui::info_menu(false, false).at(p).first == static_cast<InfoPage>(p));
    }
    // A save only gets pages of the original.
    for (std::size_t p = 0; p < ui::kAllInfoPages; ++p) {
        CHECK(static_cast<std::size_t>(ui::kept_page(static_cast<InfoPage>(p))) < sim::kInfoPages);
    }
}

TEST_CASE("information screen: Classic has its five pages and nothing else (#2416)", "[ui][info][classic]") {
    for (std::size_t wanted = 0; wanted < ui::kAllInfoPages + 1; ++wanted) {
        const auto screen = screen_on(wanted, nullptr);
        CHECK_FALSE(ui::is_own_page(screen->state().page));
        for (int round = 0; round < 3; ++round) {  // a second click on a lit place changes nothing
            for (std::size_t p = 0; p < kPlaceY.size(); ++p) {
                screen->handle(click(100, kPlaceY.at(p)));
                CHECK(screen->state().page == static_cast<InfoPage>(p));
                screen->handle(click(100, kPlaceY.at(p)));
                CHECK(screen->state().page == static_cast<InfoPage>(p));
            }
        }
    }
}

TEST_CASE("information screen: the menu of the Remake leads to every page it has (#2416)", "[ui][info]") {
    const bool book = GENERATE(true, false);
    CAPTURE(book);
    const auto with = std::make_shared<ui::OwnPages>(*pages(5));
    with->book = book;
    const auto screen = screen_on(0, with);
    openmoo2::test::walk_held(*screen);
    const ui::InfoMenu menu = ui::info_menu(true, book);
    for (std::size_t p = 0; p < kPlaceY.size(); ++p) {
        if (p == 0) {
            continue;  // open already
        }
        screen->handle(click(100, kPlaceY.at(p)));
        CHECK(screen->state().page == menu.at(p).first);
        screen->handle(click(100, kPlaceY.at(p)));
        CHECK(screen->state().page == menu.at(p).second.value_or(menu.at(p).first));
        screen->handle(click(100, kPlaceY.at(p)));
        CHECK(screen->state().page == menu.at(p).first);
    }
    CHECK(screen_on(5, pages(5))->state().page == InfoPage::over_time);
    CHECK(screen_on(6, pages(5))->state().page == InfoPage::game_wars);
}

TEST_CASE(
    "information screen: CODEX stands beside RETURN in every window, and no page has something else there (#2480)",
    "[ui][info]") {
    std::string done;
    const ui::InfoScreen::Codex does{.open =
                                         [&done] {
                                             done += "open ";
                                             return ui::Transition::stay();
                                         },
                                     .explain =
                                         [&done] {
                                             done += "explain ";
                                             return ui::Transition::stay();
                                         }};
    // The buttons below the pages in their real sizes, and so many races that MORE is there in small windows.
    const auto art = std::make_shared<ui::InfoArt>(*hand_made_art());
    constexpr std::array<std::int32_t, sim::kHistoryGraphs> kWide{86, 77, 49, 41};
    for (std::size_t g = 0; g < kWide.size(); ++g) {
        art->graph_buttons.at(g) = {picture(kWide.at(g), 19), picture(kWide.at(g), 19)};
    }
    art->more_button = {picture(58, 21), picture(58, 21)};
    art->return_pressed = picture(ui::kInfoReturn.w, ui::kInfoReturn.h);
    const auto screen_of = [&art](std::size_t page) {
        sim::InfoView view;
        view.page = page;
        view.graphs = {true, true, true, true};
        view.stat_empires.resize(8);
        auto out = std::make_unique<ui::InfoScreen>(view, art);
        out->set_own_pages(pages(5));
        return out;
    };
    const auto touch = [](const render::Rect& a, const render::Rect& b) {
        return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
    };
    for (const render::Size size : {render::Size{640, 480},
                                    {640, 512},
                                    {640, 720},
                                    {690, 480},
                                    {720, 480},
                                    {768, 480},
                                    {854, 480},
                                    {960, 720},
                                    {1280, 540},
                                    {1280, 720}}) {
        CAPTURE(size.w, size.h);
        const ui::InfoPlaces places = ui::InfoPlaces::for_canvas(size);
        const render::Rect field = ui::codex_field(places);
        const render::Rect frame{442 + places.extra(), 418 + places.down(), 198, 62};
        const render::Point middle{field.x + field.w / 2, field.y + field.h / 2};
        const auto screen = screen_of(0);
        screen->set_canvas(size);
        CHECK_FALSE(screen->codex_at(middle));  // nobody has given it anything to do
        const auto before = screen->mark_fields().places;
        for (std::size_t g = 0; g < kWide.size(); ++g) {  // as in the original
            constexpr std::array<std::int32_t, sim::kHistoryGraphs> kColumns{233, 323, 404, 457};
            CHECK(std::ranges::count(before, render::Rect{kColumns.at(g), 427 + places.down(), kWide.at(g), 19}) == 1);
        }
        screen->set_codex(does);
        CHECK(screen->codex_at(middle));
        CHECK(screen->mark_fields().places.size() == before.size() + 1);
        CHECK(screen->click_sound(middle) == ui::ClickSound::button);
        done.clear();
        screen->handle(at(ui::InputEvent::Type::mouse_down, middle.x, middle.y));
        ui::InputEvent right = at(ui::InputEvent::Type::mouse_down, middle.x, middle.y);
        right.button = ui::MouseButton::right;
        screen->handle(right);
        CHECK(done == "open explain ");
        const auto own = screen->help().own;
        CHECK(std::ranges::find(own, field) != own.end());
        // The light of both lies on their plates alone, in the light of metal (#2517).
        const ui::MarkFields light = screen->mark_fields();
        for (std::size_t back = 1; back <= 2; ++back) {  // RETURN is the last place, CODEX the one before
            CAPTURE(back);
            const auto part = std::ranges::find(light.parts, light.places.size() - back, &ui::LitPart::place);
            REQUIRE(part != light.parts.end());
            const std::int32_t left = back == 1 ? 546 : 472;
            CHECK(part->area == render::Rect{left + places.extra(), 439 + places.down(), 65, 20});
            CHECK(part->light == ui::MarkLight::metal);
            CHECK(part->plate);
            CHECK(part->strong == 1);
        }
        // The two fields meet at the rim of CODEX's plate. RETURN held down is drawn without the old end of the frame.
        const render::Rect back_field{540 + places.extra(), 434 + places.down(), 86, 30};
        CHECK(field == render::Rect{461 + places.extra(), 434 + places.down(), 79, 30});
        CHECK(ui::return_field(screen->state().places) == back_field);
        const auto held = screen->held_buttons();
        CHECK(held.front().field == back_field);
        REQUIRE(held.front().picture != nullptr);
        CHECK(held.front().picture->size == render::Size{86, 30});
        CHECK(held.front().at == render::Point{540 + places.extra(), 434 + places.down()});
        CHECK(screen->codex_at({field.x + field.w - 1, middle.y}));
        // The second half of a double click on what lay here before presses nothing.
        done.clear();
        ui::InputEvent twice = at(ui::InputEvent::Type::mouse_down, middle.x, middle.y);
        twice.clicks = 2;
        CHECK(screen->handle(twice).kind == ui::Transition::Kind::stay);
        CHECK(done.empty());
        // Close of the encyclopedia lies over RETURN at 640x480: its second half does not leave (#2681).
        const render::Point on_return{back_field.x + back_field.w / 2, back_field.y + back_field.h / 2};
        ui::InputEvent leaves = at(ui::InputEvent::Type::mouse_down, on_return.x, on_return.y);
        leaves.clicks = 2;
        CHECK(screen->handle(leaves).kind == ui::Transition::Kind::stay);
        const auto plain = screen_of(0);  // without the encyclopedia nothing lay there
        plain->set_canvas(size);
        CHECK(plain->handle(leaves).kind == ui::Transition::Kind::pop);
        leaves.clicks = 1;
        CHECK(screen->handle(leaves).kind == ui::Transition::Kind::pop);
        // Only CODEX and RETURN are in the frame on any page, and no two places below a page touch each other.
        for (std::size_t p = 0; p < ui::kAllInfoPages; ++p) {
            CAPTURE(p);
            const auto page = screen_of(p);
            page->set_codex(does);
            page->set_canvas(size);
            openmoo2::test::walk_held(*page);
            const auto fields = page->mark_fields().places;
            CHECK(std::ranges::count(fields, field) == 1);
            // Tab comes to the first button of the page, and without one to RETURN, never to CODEX.
            const auto marks = page->mark_fields();
            CHECK_FALSE(marks.places.at(marks.areas.back().first) == field);
            CHECK(std::ranges::count_if(fields, [&](const render::Rect& r) { return touch(r, frame); }) == 2);
            const render::Point back{field.x + field.w + 40, middle.y};
            CHECK(page->handle(click(back.x, back.y)).kind == ui::Transition::Kind::pop);
        }
        // The four buttons of the history: their clicks and their sound are where they stand, one or two rows.
        std::array<render::Rect, sim::kHistoryGraphs> buttons{};
        for (std::size_t g = 0; g < kWide.size(); ++g) {
            CAPTURE(g);
            const render::Point corner = ui::graph_button_at(screen->state().places, g);
            buttons.at(g) = {corner.x, corner.y, kWide.at(g), 19};
            const auto fields = screen->mark_fields().places;
            CHECK(std::ranges::count(fields, buttons.at(g)) == 1);
            CHECK(corner.x >= 213);
            CHECK(corner.y >= 414 + places.down());  // the graph's plate ends above it
            CHECK(corner.y + 19 <= 456 + places.down());
            for (std::size_t other = 0; other < g; ++other) {
                CHECK_FALSE(touch(buttons.at(g), buttons.at(other)));
            }
            const bool on = screen->state().graphs.at(g);
            CHECK(screen->click_sound({corner.x + 5, corner.y + 5}) == ui::ClickSound::button);
            screen->handle(click(corner.x + 5, corner.y + 5));
            CHECK(screen->state().graphs.at(g) != on);
        }
        CHECK((buttons[0].y == buttons[3].y) == (size.w >= 700));
    }
}

TEST_CASE(
    "information screen: no CODEX without the encyclopedia, also when it is switched while the screen is open, and "
    "none in Classic (#2480)",
    "[ui][info][classic]") {
    const ui::InfoScreen::Codex does{.open = [] { return ui::Transition::stay(); }};
    constexpr render::Size kWide{1280, 540};
    const render::Rect field = ui::codex_field(ui::InfoPlaces::for_canvas(kWide));
    const render::Point middle{field.x + field.w / 2, field.y + field.h / 2};
    bool book = true;
    const auto remake = screen_on(0, pages(5));
    remake->set_book([&book] { return book; });
    remake->set_codex(does);
    remake->set_canvas(kWide);
    CHECK(remake->codex_at(middle));
    book = false;
    remake->handle(at(ui::InputEvent::Type::mouse_move, 1, 1));
    CHECK_FALSE(remake->codex_at(middle));
    book = true;
    remake->handle(at(ui::InputEvent::Type::mouse_move, 1, 1));
    CHECK(remake->codex_at(middle));
    const auto classic = screen_on(0, nullptr);  // Classic has no pages of the Remake
    classic->set_codex(does);
    classic->set_canvas(kWide);
    CHECK_FALSE(classic->codex_at(middle));
}

namespace {

// A frame of the screen drawn here: every dot around the plate has another grey than its neighbours, the plate is
// light with a black bar for the word. Colours 1 .. 63 are greys, 100 is orange, 191 a lighter orange that pulses.
std::shared_ptr<ui::InfoArt> art_with_plate() {
    auto art = std::make_shared<ui::InfoArt>(*hand_made_art());
    formats::PalettePart colours;
    colours.colours.assign(256, formats::Vga6{0, 63, 0});
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        colours.colours[i] = {v, v, v};
    }
    colours.colours[100] = {60, 32, 2};
    colours.colours[191] = {63, 34, 0};
    art->palette = colours;
    render::Framebuffer8 frame(ui::kScreenSize, 5);
    for (std::int32_t y = 418; y < 480; ++y) {
        for (std::int32_t x = 442; x < 640; ++x) {
            frame.put({x, y}, static_cast<std::uint8_t>(8 + ((x * 3) + (y * 5)) % 23));
        }
    }
    const render::Rect plate = ui::kInfoPlate;
    for (std::int32_t y = plate.y; y < plate.y + plate.h; ++y) {
        for (std::int32_t x = plate.x; x < plate.x + plate.w; ++x) {
            frame.put({x, y}, static_cast<std::uint8_t>(50 + (x % 3)));
        }
    }
    frame.fill_rect({560, 444, 30, 9}, 2);
    art->background = std::make_shared<const render::Sprite>(ui::make_holed_sprite(frame, frame));
    // RETURN held down as the original has it: the same dots once more.
    render::Framebuffer8 same({ui::kInfoReturn.w, ui::kInfoReturn.h});
    for (std::int32_t y = 0; y < ui::kInfoReturn.h; ++y) {
        for (std::int32_t x = 0; x < ui::kInfoReturn.w; ++x) {
            same.put({x, y}, frame.at({x + ui::kInfoReturn.x, y + ui::kInfoReturn.y}));
        }
    }
    art->return_pressed = std::make_shared<const render::Sprite>(ui::make_holed_sprite(same, same));
    return art;
}

std::unique_ptr<ui::InfoScreen> screen_with(const std::shared_ptr<const ui::InfoArt>& art, bool remake, bool codex) {
    sim::InfoView view;
    view.page = 3;
    auto out = std::make_unique<ui::InfoScreen>(view, art);
    if (remake) {
        auto own = std::make_shared<ui::OwnPages>(*pages(5));
        own->book = codex;
        out->set_own_pages(own);
        out->set_codex({.open = [] { return ui::Transition::stay(); }});
    }
    return out;
}

// The button whose field has the point.
ui::HeldButton held_at(const ui::InfoScreen& screen, render::Point at) {
    for (const ui::HeldButton& b : screen.held_buttons()) {
        if (b.field.contains(at)) {
            return b;
        }
    }
    return {};
}

}  // namespace

TEST_CASE("information screen: RETURN and CODEX look pressed while they are held, in Classic RETURN as ever (#2621)",
          "[ui][info][classic]") {
    const auto art = art_with_plate();
    REQUIRE_FALSE(ui::shows_press(*art->background, *art->return_pressed, {535, 434}));
    for (const render::Size size : {render::Size{640, 480}, {854, 480}, {1280, 540}, {640, 512}}) {
        for (const bool codex : {false, true}) {
            CAPTURE(size.w, size.h, codex);
            const auto screen = screen_with(art, true, codex);
            screen->set_canvas(size);
            const render::Point moved{size.w - 640, size.h - 480};
            const auto& shown = screen->state().wide_background ? screen->state().wide_background : art->background;
            const ui::PixelImage frame = ui::to_pixels(*shown);
            for (const std::int32_t left : {546, 472}) {
                if (left == 472 && !codex) {
                    continue;
                }
                CAPTURE(left);
                const render::Point plate{left + moved.x, 439 + moved.y};
                const ui::HeldButton held = held_at(*screen, {plate.x + 30, plate.y + 10});
                REQUIRE(held.picture != nullptr);
                CHECK(held.at == plate);
                REQUIRE(held.picture->size == render::Size{65, 20});
                const ui::PixelImage look = ui::to_pixels(*held.picture);
                int ink = 0;
                int lit = 0;
                for (std::int32_t y = 1; y < 20; ++y) {
                    for (std::int32_t x = 1; x < 65; ++x) {
                        const std::int16_t was = frame.at(plate.x + x - 1, plate.y + y - 1);
                        const std::int16_t is = look.at(x, y);
                        CHECK(is != 191);  // a colour that pulses
                        ink += was == 2 ? 1 : 0;
                        lit += is == 100 ? 1 : 0;
                        if (was == 2) {
                            CHECK(is == 100);  // the word is orange, one dot farther to the right and down
                        } else if (y < 6 || y > 14) {
                            CHECK(is == was);  // so is the metal
                        }
                    }
                }
                CHECK(ink > 100);
                CHECK(lit >= ink);
                for (std::int32_t x = 1; x < 65; ++x) {
                    CHECK(look.at(x, 0) == frame.at(plate.x + x, plate.y + 20));  // the dark line above it
                }
            }
        }
    }
    // Classic: the picture of the data at its place, whatever it shows.
    const auto classic = screen_with(art, false, false);
    const ui::HeldButton held = held_at(*classic, {578, 449});
    CHECK(held.picture == art->return_pressed.get());
    CHECK(held.at == render::Point{535, 434});
    CHECK(held.field == ui::kInfoReturn);
    CHECK_FALSE(classic->state().wide_background);
    // A picture of a mod that shows something stays in the Remake, too.
    const auto other = std::make_shared<ui::InfoArt>(*art);
    render::Framebuffer8 red({ui::kInfoReturn.w, ui::kInfoReturn.h}, 100);
    other->return_pressed = std::make_shared<const render::Sprite>(ui::make_holed_sprite(red, red));
    CHECK(held_at(*screen_with(other, true, false), {578, 449}).picture == other->return_pressed.get());
    CHECK(held_at(*screen_with(other, true, true), {578, 449}).picture->size == render::Size{86, 30});
    // Beside CODEX the picture of a mod keeps RETURN's rim. One that only shows something left of it, where CODEX's
    // frame is now, would show nothing: ours takes its place.
    const auto changed_at = [&art](std::int32_t from, std::int32_t to) {
        auto out = std::make_shared<ui::InfoArt>(*art);
        render::Framebuffer8 look({ui::kInfoReturn.w, ui::kInfoReturn.h});
        render::draw_sprite(look, *art->return_pressed, {0, 0}, nullptr);
        look.fill_rect({from - ui::kInfoReturn.x, 5, to - from, 20}, 100);
        out->return_pressed = std::make_shared<const render::Sprite>(ui::make_holed_sprite(look, look));
        return out;
    };
    const auto rim_screen = screen_with(changed_at(540, 546), true, true);
    const ui::HeldButton rim = held_at(*rim_screen, {578, 449});
    CHECK(rim.at == render::Point{540, 434});
    CHECK(ui::to_pixels(*rim.picture).at(0, 10) == 100);
    const auto hidden_screen = screen_with(changed_at(535, 540), true, true);
    CHECK(held_at(*hidden_screen, {578, 449}).at == render::Point{546, 439});
}

TEST_CASE("information screen: a mod's background of another size opens, and RETURN is held as in the data (#2621)",
          "[ui][info]") {
    const auto art = art_with_plate();
    for (const render::Size size : {render::Size{640, 450}, {600, 480}, {320, 200}, {640, 500}}) {
        const auto other = std::make_shared<ui::InfoArt>(*art);
        const render::Framebuffer8 picture(size, 7);
        other->background = std::make_shared<const render::Sprite>(ui::make_holed_sprite(picture, picture));
        for (const bool codex : {false, true}) {
            CAPTURE(size.w, size.h, codex);
            const auto screen = screen_with(other, true, codex);
            const ui::HeldButton held = held_at(*screen, {578, 449});
            REQUIRE(held.picture != nullptr);
            CHECK(held.picture->size.h == ui::kInfoReturn.h);
        }
    }
}

TEST_CASE("information screen: RETURN has the same rim at its left side as CODEX (#2622)", "[ui][info]") {
    const auto art = art_with_plate();
    const ui::PixelImage original = ui::to_pixels(*art->background);
    for (const render::Size size : {render::Size{640, 480}, {854, 480}, {1280, 540}}) {
        CAPTURE(size.w, size.h);
        const auto screen = screen_with(art, true, true);
        screen->set_canvas(size);
        REQUIRE(screen->state().wide_background);
        const ui::PixelImage frame = ui::to_pixels(*screen->state().wide_background);
        const render::Point moved{size.w - 640, size.h - 480};
        for (std::int32_t y = 435; y < 461; ++y) {
            for (std::int32_t x = 540; x < 546; ++x) {
                CAPTURE(x, y);
                const std::int16_t rim = frame.at(x + moved.x, y + moved.y);
                CHECK(rim == original.at(x, y));
                CHECK(rim == frame.at(x + moved.x - ui::kCodexColumns, y + moved.y));
            }
        }
    }
}

TEST_CASE("own pages: a scale is round, has 0 in it and holds every value (#2416)", "[ui][info]") {
    CHECK(ui::curve_scale({}, ui::OwnCurve::income) == ui::CurveScale{.lowest = 0, .highest = 10});
    CHECK(ui::curve_scale(turns(80), ui::OwnCurve::income) == ui::CurveScale{.lowest = -20, .highest = 60});
    CHECK(ui::curve_scale(turns(80), ui::OwnCurve::production) == ui::CurveScale{.lowest = 0, .highest = 300});
    CHECK(ui::curve_scale(turns(80), ui::OwnCurve::food) == ui::CurveScale{.lowest = -10, .highest = 10});
    for (const std::int32_t v : {1, 9, 10, 11, 81, 99, 101, 799, 801, 30'000, 1'000'000'000}) {
        const auto scale = ui::curve_scale({{.turn = 0, .research = v}}, ui::OwnCurve::research);
        CHECK(scale.highest >= v);
        CHECK((scale.highest <= 10 || scale.highest < 2 * std::int64_t{v}));
    }
}

TEST_CASE("own pages: the plates stay apart and inside the green field on every window (#2416)", "[ui][info]") {
    for (const render::Size canvas :
         {render::Size{640, 480}, {854, 480}, {960, 540}, {1138, 480}, {1280, 540}, {1280, 720}, {640, 720}}) {
        const ui::InfoPlaces places = ui::InfoPlaces::for_canvas(canvas);
        CAPTURE(canvas.w, canvas.h);
        for (std::size_t k = 0; k < ui::kOwnCurves; ++k) {
            const render::Rect a = ui::curve_plate(places, k);
            const render::Rect field = ui::curve_field(places, k);
            CHECK(a.x >= 218);
            CHECK(a.y >= 60);
            CHECK(a.x + a.w <= 613 + places.extra());
            CHECK(a.y + a.h <= 414 + places.down());
            CHECK(field.w >= 140);
            CHECK(field.h >= 50);
            CHECK(a.contains({field.x, field.y}));
            CHECK(a.contains({field.x + field.w - 1, field.y + field.h - 1}));
            for (std::size_t other = 0; other < k; ++other) {
                const render::Rect b = ui::curve_plate(places, other);
                CHECK((a.x >= b.x + b.w || b.x >= a.x + a.w || a.y >= b.y + b.h || b.y >= a.y + a.h));
            }
        }
    }
}

TEST_CASE("own pages: the pointer finds the turn below it, also with turns missing (#2416)", "[ui][info]") {
    const ui::InfoPlaces places = ui::InfoPlaces::for_canvas({640, 480});
    auto some = turns(5);
    for (const sim::TurnNumbers& t : turns(5, 95)) {
        some.push_back(t);
    }
    const render::Rect field = ui::curve_field(places, 3);
    CHECK(ui::turn_at(some, places, {field.x, field.y}) == 0);
    CHECK(ui::turn_at(some, places, {field.x + field.w - 1, field.y + 5}) == 9);
    CHECK(ui::turn_at(some, places, {field.x + field.w / 2 - 8, field.y}) == 4);  // the nearest one that is there
    CHECK_FALSE(ui::turn_at(some, places, {field.x, field.y - 1}));
    CHECK_FALSE(ui::turn_at(turns(1), places, {field.x, field.y}));
    CHECK(ui::turn_beside(some, 4, 1) == 5);  // over the gap
    CHECK(ui::turn_beside(some, 5, -1) == 4);
    CHECK(ui::turn_beside(some, 9, -10) == 5);
    CHECK(ui::turn_beside(some, 9, 10) == 9);
    CHECK(ui::turn_beside(some, 9, -sim::kHighestRecordNumber) == 0);
    CHECK(ui::turn_beside({}, 0, 1) == 0);
}

TEST_CASE("own pages with keys: the turns one by one, ten at once, the first and now (#2416)", "[ui][info][mark]") {
    auto made = screen_on(5, pages(30));
    const ui::InfoScreen* const screen = made.get();
    openmoo2::test::KeyWalk keys(std::move(made));
    keys.to_area(1);
    keys.press({Key::left});
    CHECK(screen->state().looked_turn == 28);
    keys.press({Key::left, Key::left, Key::right});
    CHECK(screen->state().looked_turn == 27);
    keys.press({Key::page_up});
    CHECK(screen->state().looked_turn == 17);
    keys.press({Key::home});
    CHECK(screen->state().looked_turn == 0);
    keys.press({Key::page_down});
    CHECK(screen->state().looked_turn == 10);
    keys.press({Key::end});
    CHECK_FALSE(screen->state().looked_turn);  // now
    // The curves have not begun: nothing to look at, and the keys go on through menu and RETURN.
    auto fresh = screen_on(5, pages(1));
    const ui::InfoScreen* const empty = fresh.get();
    openmoo2::test::KeyWalk few(std::move(fresh));
    few.press({Key::tab, Key::tab, Key::left, Key::page_up});
    CHECK_FALSE(empty->state().looked_turn);
    CHECK(empty->state().page == InfoPage::over_time);
}

TEST_CASE("own pages: the pointer leaves the curves and they show now again (#2416)", "[ui][info]") {
    const auto screen = screen_on(5, pages(30));
    const render::Rect field = ui::curve_field(screen->state().places, 0);
    const auto move = ui::InputEvent::Type::mouse_move;
    screen->handle(at(move, field.x, field.y + 3));
    CHECK(screen->state().looked_turn == 0);
    screen->handle(at(move, 100, 300));
    CHECK_FALSE(screen->state().looked_turn);
    screen->handle(at(move, field.x, field.y + 3));
    screen->handle(click(100, 63));
    CHECK_FALSE(screen->state().looked_turn);
}

TEST_CASE("own pages: their buttons are the painted ones with letters of the painted words (#2416)", "[ui][info]") {
    // Made-up buttons of the original's size: a blue ground (1) with a grey word (2) in a black ring (3) everywhere a
    // letter is taken from, and a glow (4) at the right end.
    formats::Vga6Palette palette{};
    palette[1] = {0, 2, 18};
    palette[2] = {58, 58, 58};
    palette[3] = {2, 2, 2};
    palette[4] = {20, 20, 63};
    auto art = std::make_shared<ui::InfoArt>();
    for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
        for (auto& picture_of : art->page_buttons.at(p)) {
            render::Framebuffer8 button({164, 27}, 1);
            for (std::int32_t y = 0; y < 27; ++y) {
                for (std::int32_t x = 0; x < 164; ++x) {
                    const bool word = y >= 7 && y < 18 && x >= (p == 1 || p == 4 ? 30 : 20) && x < (p == 4 ? 130 : 146);
                    button.put({x, y}, word ? (x % 3 == 0 ? std::uint8_t{3} : std::uint8_t{2})
                                            : (x >= 146 ? std::uint8_t{4} : std::uint8_t{1}));
                }
            }
            picture_of = std::make_shared<const render::Sprite>(ui::make_holed_sprite(button, button));
        }
    }
    for (const InfoPage page : {InfoPage::over_time, InfoPage::game_wars}) {
        const auto made = ui::info::own_menu_button(*art, page, palette);
        for (const ui::InfoSprite& button : made) {
            REQUIRE(button);
            CHECK(button->size == render::Size{164, 27});
            const ui::PixelImage seen = ui::to_pixels(*button);
            int first = 164;
            int last = 0;
            for (std::int32_t y = 0; y < 27; ++y) {
                for (std::int32_t x = 0; x < 164; ++x) {
                    if (const auto c = seen.at(x, y); c == 2 || c == 3) {
                        first = std::min(first, x);
                        last = std::max(last, x);
                    }
                }
                CHECK(seen.at(150, y) == 4);
            }
            CHECK(first > 30);  // a shorter word than any painted one: nothing of the old one is left
            CHECK(last < 135);
            CHECK(std::abs((first + last) / 2 - 82) <= 3);  // in the middle
        }
    }
    art->page_buttons[2][1] = nullptr;
    CHECK_FALSE(ui::info::own_menu_button(*art, InfoPage::game_wars, palette)[1]);
}

TEST_CASE("information screen: the encyclopedia is switched off and on over the open screen (#2487)", "[ui][info]") {
    bool on = true;
    const auto screen = screen_on(1, pages(5));
    screen->set_book([&on] { return on; });
    const auto look = [&screen] { screen->handle(at(ui::InputEvent::Type::mouse_move, 300, 5)); };
    const auto turn = [&screen](std::size_t place) {
        screen->handle(click(100, kPlaceY.at(place)));
        return screen->state().page;
    };
    REQUIRE(screen->state().page == InfoPage::over_time);  // the lists are in the encyclopedia
    CHECK(turn(4) == InfoPage::game_wars);
    on = false;
    look();
    CHECK(screen->state().page == InfoPage::game_wars);  // the open page stays, it is in both menus
    CHECK(turn(4) == InfoPage::reference);
    CHECK(turn(1) == InfoPage::technology);
    on = true;
    look();
    CHECK(screen->state().page == InfoPage::over_time);  // the list is gone from the menu: the page of its place
    CHECK(turn(4) == InfoPage::game_wars);
    CHECK(turn(4) == InfoPage::game_wars);
    // Classic has neither, whatever the switch says.
    const auto classic = screen_on(1, nullptr);
    classic->set_book([&on] { return on; });
    on = false;
    classic->handle(at(ui::InputEvent::Type::mouse_move, 300, 5));
    CHECK(classic->state().page == InfoPage::technology);
}

TEST_CASE("own pages: the table of the wars stays in its box with every number of empires (#2578)", "[ui][info]") {
    // Letters as high as their line, with the measures of the game's fonts.
    auto fonts = std::make_shared<render::FontSet>();
    constexpr std::array<std::int32_t, 6> kHeights{6, 9, 12, 13, 15, 23};
    for (std::size_t f = 0; f < kHeights.size(); ++f) {
        render::FontFace& face = fonts->faces[f];
        face.height = kHeights.at(f);
        face.hspace = 2;
        face.advance.fill(4);
        for (auto& glyph : face.glyphs) {
            for (std::int32_t y = 0; y < face.height; ++y) {
                glyph.push_back({0, static_cast<std::int16_t>(y), 1});
            }
        }
    }
    auto art = std::make_shared<ui::InfoArt>(*hand_made_art());
    art->fonts = fonts;
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1138, 480}, render::Size{1148, 480},
                                      render::Size{1280, 540}, render::Size{1720, 720}}) {
        for (std::size_t wars = 0; wars <= 15; ++wars) {
            CAPTURE(canvas.w, wars);
            auto own = std::make_shared<ui::OwnPages>();
            own->turns = turns(3);
            own->game.assign(6, ui::OwnFact{"mm", "mm"});
            own->counts = own->game;
            own->wars.assign(wars, ui::OwnWar{.name = "mm", .won = 1});
            ui::InfoState state;
            state.own = own;
            state.places = ui::InfoPlaces::for_canvas(canvas);
            ui::Surface surface;
            surface.set_size(canvas);
            ui::info::draw_game_page(surface, *art, state);
            int below = 0;
            for (std::int32_t y = 414 + state.places.down(); y < canvas.h; ++y) {
                below += static_cast<int>(canvas.w - std::ranges::count(std::as_const(surface).pixels().row(y), 0));
            }
            CHECK(below == 0);
            // Every row of every name is seen: no other row and no line runs through it (#2690).
            const auto drawn_with = [&](const char* name) {
                own->wars.assign(wars, ui::OwnWar{.name = name, .won = 1});
                auto drawn = std::make_unique<ui::Surface>();
                drawn->set_size(canvas);
                ui::info::draw_game_page(*drawn, *art, state);
                return drawn;
            };
            const auto named = drawn_with("mm");
            const auto nameless = drawn_with("");
            int rows = 0;
            for (std::int32_t y = 0; y < canvas.h; ++y) {
                rows +=
                    std::ranges::equal(std::as_const(*named).pixels().row(y), std::as_const(*nameless).pixels().row(y))
                        ? 0
                        : 1;
            }
            const auto lines = static_cast<int>(wars);
            CAPTURE(rows);
            CHECK((rows == lines * 9 || rows == lines * 12 || rows == lines * 13));
        }
    }
}
