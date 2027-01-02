// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// DESIGN and CODEX in the bottom bar of the galaxy map (#1892): where they are, what they do, and where they are not.
#include "openmoo2/ui/map_bar.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/settings_pages.hpp"
#include "openmoo2/ui/tooltips.hpp"

using namespace openmoo2;
using ui::BarButton;
using ui::MapLayout;

namespace {

constexpr std::array<render::Rect, ui::kPaintedBar> kOriginal{
    ui::kColoniesButton, ui::kPlanetsButton, ui::kFleetsButton, ui::kLeadersButton, ui::kRacesButton, ui::kInfoButton};

MapLayout long_layout(render::Size canvas) {
    MapLayout l = MapLayout::for_canvas(canvas);
    l.long_bar = true;
    return l;
}

// The fields of the long bar from left to right, ZOOM left out.
std::vector<render::Rect> fields(const MapLayout& l) {
    std::vector<render::Rect> out;
    for (const render::Rect& r : kOriginal) {
        out.push_back(l.place(r));
    }
    out.insert(out.begin() + 3, l.bar_button(BarButton::design));
    out.push_back(l.bar_button(BarButton::codex));
    return out;
}

ui::InputEvent press(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = button;
    e.pos = at;
    return e;
}

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

// A made-up galaxy.
sim::GalaxyView galaxy() {
    sim::GalaxyView v;
    v.width = 1518;
    v.height = 1200;
    v.stars.push_back({.x = 300, .y = 300, .size = 0});
    return v;
}

// A map whose handlers write down what was asked.
struct Map {
    explicit Map(render::Size canvas, bool remake = true) {
        screen.set_canvas(canvas);
        if (remake) {
            screen.set_design_handler([this] { return note("design "); });
            screen.set_bar_buttons(
                {.shown = [this] { return on; },
                 .codex = [this] { return note("codex "); },
                 .explain =
                     [this](BarButton b) { return note(b == BarButton::design ? "about-design " : "about-codex "); }});
        }
        screen.set_fleets_handler([this] { return note("fleets "); });
        screen.set_info_handler([this] { return note("info "); });
    }
    ui::Transition note(const char* what) {
        did += what;
        return ui::Transition::stay();
    }
    std::string click(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        did.clear();
        (void)screen.handle(press(at, button));
        return did;
    }
    bool on = true;
    std::string did;
    ui::GalaxyMapScreen screen{galaxy(), ui::MapViewport::whole_galaxy(30, 3), nullptr};
};

// A sprite with every pixel drawn.
std::shared_ptr<const render::Sprite> filled(render::Size size, auto&& colour) {
    auto out = std::make_shared<render::Sprite>();
    out->size = size;
    for (std::int32_t y = 0; y < size.h; ++y) {
        out->runs.push_back({.row = y,
                             .skip_from = 0,
                             .column = 0,
                             .offset = static_cast<std::uint32_t>(out->bytes.size()),
                             .count = static_cast<std::uint32_t>(size.w)});
        for (std::int32_t x = 0; x < size.w; ++x) {
            out->bytes.push_back(static_cast<std::uint8_t>(colour(x, y)));
        }
    }
    return out;
}

}  // namespace

TEST_CASE("long bar: only windows of 16:9 and wider have it", "[ui][galaxy][map_bar]") {
    for (const render::Size canvas : {render::Size{640, 480},
                                      {768, 480},
                                      {800, 600},
                                      {1024, 768},
                                      {1280, 800},
                                      {1280, 1024},
                                      {1920, 1200},
                                      {838, 470},
                                      {1080, 1920}}) {
        CAPTURE(canvas.w, canvas.h);
        CHECK_FALSE(ui::long_bar_fits(canvas));
    }
    for (const render::Size canvas : {render::Size{852, 480},
                                      {854, 480},
                                      {960, 540},
                                      {1146, 480},
                                      {1280, 480},
                                      {1280, 720},
                                      {1706, 480},
                                      {3440, 1440}}) {
        CAPTURE(canvas.w, canvas.h);
        CHECK(ui::long_bar_fits(canvas));
    }
}

TEST_CASE("long bar: four buttons a side in the original's order, ZOOM in the middle", "[ui][galaxy][map_bar]") {
    const render::Size canvas =
        GENERATE(render::Size{840, 480}, render::Size{854, 480}, render::Size{960, 540}, render::Size{1146, 480},
                 render::Size{1280, 480}, render::Size{1720, 720}, render::Size{4096, 1080});
    CAPTURE(canvas.w, canvas.h);
    const MapLayout l = long_layout(canvas);
    const MapLayout six = MapLayout::for_canvas(canvas);
    const std::vector<render::Rect> f = fields(l);
    REQUIRE(f.size() == ui::kLongBar);
    const render::Rect zoom = l.place(ui::kZoomInButton);
    CHECK(zoom == six.place(ui::kZoomInButton));
    CHECK(l.place(ui::kZoomOutButton) == six.place(ui::kZoomOutButton));
    CHECK(l.place(ui::kTurnButton) == six.place(ui::kTurnButton));
    CHECK(l.place(ui::kGameButton) == six.place(ui::kGameButton));
    for (std::size_t k = 0; k < f.size(); ++k) {
        CAPTURE(k);
        CHECK(f[k].w >= 64);
        CHECK(f[k].y == (k < ui::kBarSide ? 434 : 435) + l.extra_rows());
        if (k > 0) {
            CHECK(f[k].x > f[k - 1].x + f[k - 1].w);
        }
        // All of one side are as wide as each other, but for a rounded column and the leaning ends.
        CHECK(std::abs(f[k].w - f[k < ui::kBarSide ? 0 : ui::kBarSide].w) <= 5);
    }
    CHECK(f[3].x + f[3].w < zoom.x);
    CHECK(f[4].x > zoom.x + zoom.w);
    CHECK(f.back().x + f.back().w < l.place(ui::kTurnButton).x);
    CHECK(f.front().x == ui::kColoniesButton.x);
    CHECK(six.bar_button(BarButton::design).empty());
}

TEST_CASE("long bar: the buttons do what their keys do, and a right click explains them", "[ui][galaxy][map_bar]") {
    Map m({1146, 480});
    REQUIRE(m.screen.long_bar());
    const MapLayout l = long_layout({1146, 480});
    const render::Point design = middle(l.bar_button(BarButton::design));
    const render::Point codex = middle(l.bar_button(BarButton::codex));
    CHECK(m.screen.bar_button_at(design) == BarButton::design);
    CHECK(m.screen.bar_button_at(codex) == BarButton::codex);
    CHECK(m.click(design) == "design ");
    CHECK(m.click(codex) == "codex ");
    CHECK(m.click(design, ui::MouseButton::right) == "about-design ");
    CHECK(m.click(codex, ui::MouseButton::right) == "about-codex ");
    CHECK(m.click(middle(l.place(ui::kFleetsButton))) == "fleets ");
    CHECK(m.click(middle(l.place(ui::kInfoButton))) == "info ");
    CHECK(m.screen.click_sound(design) == ui::ClickSound::button);
    // A box over the map gives way to them, also for the explanation.
    CHECK(m.screen.pass_for(press(design)) == ui::BoxPass::hide);
    CHECK(m.screen.pass_for(press(codex, ui::MouseButton::right)) == ui::BoxPass::hide);

    // Without a mouse: the bar is one area, the new buttons stand in it at their places.
    const ui::MarkFields marks = m.screen.mark_fields();
    const auto has = [&](const render::Rect& r) { return std::ranges::find(marks.places, r) != marks.places.end(); };
    CHECK(has(l.bar_button(BarButton::design)));
    CHECK(has(l.bar_button(BarButton::codex)));
    CHECK(std::ranges::count_if(m.screen.held_buttons(), [&](const ui::HeldButton& b) {
              return b.field == l.bar_button(BarButton::design) || b.field == l.bar_button(BarButton::codex);
          }) == 2);
}

TEST_CASE("long bar: not in Classic, not in a narrow window, not with the switch off", "[ui][galaxy][map_bar]") {
    CHECK_FALSE(ComfortFeatures::none().map_buttons);  // what Classic uses
    const render::Rect design = long_layout({1146, 480}).bar_button(BarButton::design);
    const auto six = [&](Map& m, render::Size canvas) {
        CHECK_FALSE(m.screen.long_bar());
        CHECK_FALSE(m.screen.bar_button_at(middle(design)));
        // Nothing of them for the keyboard either, not even an empty place.
        const ui::MarkFields marks = m.screen.mark_fields();
        CHECK(std::ranges::find(marks.places, design) == marks.places.end());
        CHECK(std::ranges::none_of(marks.places, [](const render::Rect& r) { return r.empty(); }));
        const MapLayout l = MapLayout::for_canvas(canvas);
        CHECK(m.click(middle(l.place(ui::kFleetsButton))) == "fleets ");
        CHECK(m.click(middle(l.place(ui::kInfoButton))) == "info ");
    };
    Map classic({1146, 480}, false);
    six(classic, {1146, 480});
    for (const render::Size canvas : {render::Size{640, 480}, {768, 480}, {1280, 800}}) {
        Map narrow(canvas);
        six(narrow, canvas);
    }
    // The switch works at once, both ways.
    Map m({1146, 480});
    ui::Surface surface;
    surface.set_width(1146);
    m.on = false;
    m.screen.draw(surface);
    six(m, {1146, 480});
    m.on = true;
    m.screen.draw(surface);
    CHECK(m.screen.long_bar());
    // The window becomes narrow and wide again.
    m.screen.set_canvas({768, 480});
    CHECK_FALSE(m.screen.long_bar());
    m.screen.set_canvas({854, 480});
    CHECK(m.screen.long_bar());
}

TEST_CASE("long bar: the help of the original's buttons follows them", "[ui][galaxy][map_bar]") {
    const render::Size canvas = GENERATE(render::Size{854, 480}, render::Size{1280, 480}, render::Size{1720, 720});
    const MapLayout l = long_layout(canvas);
    const ui::ScreenHelp help = ui::help::galaxy_map(canvas, true);
    constexpr std::array<std::size_t, ui::kPaintedBar> kRecords{293, 294, 295, 297, 298, 299};
    for (std::size_t k = 0; k < kOriginal.size(); ++k) {
        const render::Point at = middle(l.place(kOriginal.at(k)));
        CHECK(help.record_at(at) == kRecords.at(k));
        // The same for a box over the map, whose own frame starts elsewhere.
        CHECK(ui::help::map_popup(canvas, {100, 0}, {}, true).record_at({at.x - 100, at.y}) == kRecords.at(k));
    }
    CHECK(help.record_at(middle(l.place(ui::kZoomInButton))) == 300U);
    CHECK(help.record_at(middle(l.place(ui::kTurnButton))) == 296U);
    // The new ones have words of our own and no record.
    for (const BarButton b : ui::kBarButtons) {
        const render::Rect r = l.bar_button(b);
        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
            REQUIRE_FALSE(help.record_at({x, r.y + r.h / 2}));
        }
    }
}

TEST_CASE("map bar: the outer limit follows each slanted button up to its joints at every size (#2432)",
          "[ui][galaxy][map_bar][mark]") {
    const auto [canvas, switched] = GENERATE(table<render::Size, bool>({{{640, 480}, true},
                                                                        {{800, 600}, true},
                                                                        {{854, 480}, true},
                                                                        {{1280, 540}, true},
                                                                        {{1280, 540}, false},
                                                                        {{1708, 720}, true}}));
    CAPTURE(canvas.w, canvas.h, switched);
    Map m(canvas);
    m.on = switched;
    ui::Surface surface;
    surface.set_size(canvas);
    m.screen.draw(surface);
    const ui::MarkFields marks = m.screen.mark_fields();
    MapLayout l = MapLayout::for_canvas(canvas);
    l.long_bar = m.screen.long_bar();
    const std::size_t count = l.long_bar ? ui::kLongBar : ui::kPaintedBar;
    std::vector<MapLayout::BarShape> shapes;
    int corners = 0;
    for (std::size_t k = 0; k < count; ++k) {
        shapes.push_back(l.bar_shape(k));
        const MapLayout::BarShape& s = shapes.back();
        REQUIRE(s.plate);
        CHECK(s.area.y == ui::kBarButtonTop + l.extra_rows());
        CHECK(s.plate->size.w == s.area.w);
        // From joint to joint in every row, and only the few dark dots of a joint between two buttons. Behind the last
        // one of the left side ZOOM stands.
        constexpr std::int32_t kCorner = 6;  // rows of the round corners
        constexpr std::int32_t kSide = 12;   // from here on the sides are the joints
        std::vector<std::int32_t> firsts;
        std::vector<std::int32_t> lasts;
        for (std::int32_t y = 0; y < s.area.h; ++y) {
            const auto inside = [&](const MapLayout::BarShape& b, std::int32_t x) {
                return x >= b.area.x && x < b.area.x + b.area.w &&
                       b.plate->bytes.at(static_cast<std::size_t>(y * b.area.w + x - b.area.x)) != 0;
            };
            std::int32_t last = s.area.x + s.area.w - 1;
            while (last > s.area.x && !inside(s, last)) {
                --last;
            }
            std::int32_t first = s.area.x;
            while (first < last && !inside(s, first)) {
                ++first;
            }
            CAPTURE(k, y, first, last);
            CHECK(last - first + 1 >= (y < kCorner ? 56 : 66));
            if (k > 0 && k != count / 2) {
                std::int32_t joint = 0;
                while (joint < 20 && !inside(shapes[k - 1], first - 1 - joint)) {
                    ++joint;
                }
                CHECK(joint >= 1);
                CHECK(joint <= (y < kSide ? 14 : 4));
            }
            firsts.push_back(first);
            lasts.push_back(last);
        }
        // The upper corners are round (#2513) and end at the curve round the slot, not at the bevel outside of it
        // (#2594): the first row is much shorter than the button, and the edge goes out by small steps, without an ear.
        CHECK((lasts.at(kSide) - firsts.at(kSide)) - (lasts.front() - firsts.front()) >= 8);
        for (const auto& [edge, way] : {std::pair{&firsts, -1}, std::pair{&lasts, 1}}) {
            CAPTURE(k, way);
            CHECK((edge->at(1) - edge->at(0)) * way == 1);
            for (std::size_t y = 1; y <= static_cast<std::size_t>(kSide); ++y) {
                const std::int32_t out = (edge->at(y) - edge->at(y - 1)) * way;
                CAPTURE(y, out);
                CHECK(out <= 2);
                CHECK(out >= (y < static_cast<std::size_t>(kCorner) ? 0 : -1));
            }
            ++corners;
        }
    }
    CHECK_FALSE(l.bar_shape(count).plate);
    CHECK(corners == 2 * static_cast<int>(count));
    // A map without pictures has no mask, but the same click targets.
    CHECK(std::ranges::none_of(marks.parts, [](const auto& part) { return part.keeps != nullptr; }));
    CHECK(std::ranges::count_if(marks.places, [&](const auto& field) {
              return field.y >= ui::kBarButtonTop + l.extra_rows();
          }) == (l.long_bar ? 4 : 2));
}

// A pair of pictures with a sloping face, reflected dots on the frame and a blank row across the middle.
TEST_CASE("map bar: the mask closes holes, drops gleams and leaves a dark rim (#2937)", "[ui][galaxy][map_bar][mark]") {
    const auto limit = filled({24, 16}, [](int x, int y) { return x >= 5 - y / 4 && x < 21 ? 1 : 0; });
    const MapLayout::BarShape bounds{{21, 12, 24, 16}, limit};
    const render::Framebuffer8 up({80, 60}, 7);
    const auto down = filled({24, 16}, [](int x, int y) {
        const bool face = y >= 2 && y < 14 && x >= 6 - y / 4 && x < 20 && x != 12 && y != 7;
        if (y == 4 && x < 11) {
            return 7;  // a gap at the left of the strip
        }
        return face || (x == 0 && y == 5) || (x == 20 && y == 8) ? 10 : 7;
    });
    const auto shape = bounds.moving_face(up, *down, {21, 12});
    REQUIRE(shape.plate);
    CHECK(shape.area == bounds.area);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 24; ++x) {
            CAPTURE(x, y);
            const auto v = shape.plate->bytes.at(static_cast<std::size_t>(24 * y + x));
            CHECK((v != 0) == (y >= 3 && y < 13 && x >= 7 - (y - 1) / 4 && x < 19));
        }
    }
    CHECK(shape.plate->bytes.at(24 * 7 + 12) == 3);
    CHECK(shape.plate->bytes.at(24 * 7 + 18) == 3);
    const auto still = filled({24, 16}, [](int, int) { return 7; });
    CHECK_FALSE(bounds.moving_face(up, *still, {21, 12}).plate);
}

// A synthetic frame lets us compare the keyboard mark with the unlit pointer and Classic.
TEST_CASE("map bar: only the Remake keyboard lights the button (#2937)", "[ui][galaxy][map_bar][mark][classic]") {
    const bool classic = GENERATE(false, true);
    auto art = std::make_shared<ui::GalaxyMapArt>();
    art->base_palette.at(7) = {10, 10, 10};
    art->base_palette.at(8) = {30, 30, 30};
    art->base_palette.at(64) = {23, 24, 26};  // closer, but off the metal ramp
    art->frame = filled({640, 480}, [](int, int) { return 7; });
    art->turn_button = filled({65, 26}, [](int, int) { return 7; });
    art->pressed.at(1) = filled({65, 26}, [](int, int) { return 8; });
    auto map = std::make_unique<ui::GalaxyMapScreen>(galaxy(), ui::MapViewport::whole_galaxy(30, 3), art);
    map->set_turn_handler([] { return ui::Transition::stay(); });
    if (!classic) {
        map->set_bar_buttons({.shown = [] { return true; }});
    }
    ui::ScreenStack stack;
    stack.set_original_keys([classic] { return classic; });
    stack.set_fade_speed(0);
    stack.push(std::move(map));
    ui::Surface surface;
    const auto at = middle(ui::kTurnButton);
    const auto colour = [&] {
        stack.draw(surface);
        return surface.pixels().at(at);
    };
    CHECK(colour() == 7);
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = at;
    stack.handle(move);
    CHECK(colour() == 7);
    ui::InputEvent tab;
    tab.key = ui::Key::tab;
    stack.handle(tab);  // the map
    stack.handle(tab);  // TURN
    CHECK(colour() == (classic ? 7 : 8));
    ++move.pos.x;
    stack.handle(move);
    CHECK(colour() == 7);
}

// The word stands in the columns 258 to 300 of the painted frame, measured in the picture (#2513).
TEST_CASE("map: the bounds of GAME reach as far to the left of the word as to the right", "[ui][galaxy][mark]") {
    const render::Size canvas = GENERATE(render::Size{640, 480}, render::Size{1280, 540}, render::Size{1708, 720});
    CAPTURE(canvas.w);
    const MapLayout l = MapLayout::for_canvas(canvas);
    const render::Rect light = l.place(ui::kGameLight);
    const render::Rect word = l.place({258, 8, 43, 10});
    CHECK(word.x - light.x == light.x + light.w - word.x - word.w);
    CHECK(word.x - light.x == 9);
    CHECK(render::intersect(l.place(ui::kGameButton), light) == l.place(ui::kGameButton));
}

TEST_CASE("long bar: the words about the new buttons", "[ui][galaxy][map_bar]") {
    CHECK(ui::bar_button_tooltip(BarButton::design, "D", Language::english).starts_with("Ship design (D)\n"));
    CHECK(ui::bar_button_tooltip(BarButton::codex, "", Language::german).starts_with("Enzyklopädie\n"));
    for (const BarButton b : ui::kBarButtons) {
        for (const Language language : {Language::english, Language::german}) {
            const ui::BarButtonHelp help = ui::bar_button_help(b, "Q", language);
            CHECK_FALSE(help.title.empty());
            CHECK(help.text.find("Q") != std::string::npos);
            // The page of the settings by its name there.
            const auto page = ui::settings_page_info(ui::SettingsPage::interface_page).title.in(language);
            CHECK(help.text.find(page) != std::string::npos);
        }
    }
}

TEST_CASE("long bar: the help of DESIGN promises no own ships where the game designs them (#2460)",
          "[ui][galaxy][map_bar]") {
    for (const Language language : {Language::english, Language::german}) {
        const bool de = language == Language::german;
        const ui::BarButtonHelp own = ui::bar_button_help(BarButton::design, "Q", language);
        const ui::BarButtonHelp game = ui::bar_button_help(BarButton::design, "Q", language, false);
        const std::string promise = de ? "eigene Schiffe" : "your own ships";
        CHECK(own.text.find(promise) != std::string::npos);
        CHECK(game.text.find(promise) == std::string::npos);
        CHECK(game.text.find(de ? "TACTICAL COMBAT aus" : "Tactical Combat is off") != std::string::npos);
        CHECK(game.title == own.title);
        // What follows, the key and the page of the settings, is the same.
        const auto rest = [&](const std::string& text) {
            return text.substr(text.find(de ? " Die Taste" : " The key"));
        };
        CHECK(rest(game.text) == rest(own.text));
        // CODEX has nothing to do with it.
        CHECK(ui::bar_button_help(BarButton::codex, "Q", language, false).text ==
              ui::bar_button_help(BarButton::codex, "Q", language).text);
    }
}

TEST_CASE("long bar: put together from the painted parts without a hole", "[ui][galaxy][map_bar]") {
    // A frame of even metal with a dark line at every joint; the button that is down is brighter.
    const auto metal = [](std::int32_t x, std::int32_t) {
        const bool joint = x == 82 || x == 158 || x == 384 || x == 460;
        return joint ? 5 : 12;
    };
    const auto frame = filled({640, 480}, metal);
    constexpr std::array<std::int32_t, ui::kPaintedBar> kFoot{4, 82, 158, 308, 384, 460};  // the buttons begin there
    std::array<std::shared_ptr<const render::Sprite>, ui::kPaintedBar> pressed;
    std::array<render::Point, ui::kPaintedBar> at;
    for (std::size_t k = 0; k < pressed.size(); ++k) {
        const std::int32_t corner = k < 3 ? 0 : 306;
        const std::int32_t own = kFoot.at(k);
        pressed.at(k) = filled({k < 3 ? 239 : 237, 52}, [=](std::int32_t x, std::int32_t y) {
            const std::int32_t column = x + corner;
            return column > own && column < own + 74 ? 15 : metal(column, y);
        });
        at.at(k) = {k < 3 ? 0 : 306, 425};
    }
    const auto parts = ui::BarParts::from(frame.get(), pressed, at);
    REQUIRE(parts);
    const std::int32_t width = GENERATE(840, 854, 960, 1146, 1280, 2560);
    CAPTURE(width);
    const ui::PixelImage bar = parts->bar(width);
    REQUIRE(bar.size == render::Size{width, ui::kBarRows});
    CHECK(std::ranges::all_of(bar.pixels, [](std::int16_t v) { return v >= 3 && v <= 12; }));
    // Six dark lines at the foot: three joints on each side of ZOOM.
    const std::int32_t foot = 474 - ui::kBarRow;
    std::vector<std::int32_t> lines;
    for (std::int32_t x = 0; x < width; ++x) {
        if (bar.at(x, foot) == 5) {
            lines.push_back(x);
        }
    }
    const ui::LongBar places{width};
    CHECK(lines == std::vector<std::int32_t>{places.left(1), places.left(2), places.left(3), places.left(5),
                                             places.left(6), places.left(7)});
    // The new words are there: ink on the plates of the two new buttons.
    for (const BarButton b : ui::kBarButtons) {
        const render::Rect r = places.field(b);
        std::int32_t dark = 0;
        for (std::int32_t y = 442 - ui::kBarRow; y < 451 - ui::kBarRow; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                dark += bar.at(x, y) < 6 ? 1 : 0;
            }
        }
        CHECK(dark > 20);
    }
    // A button that is down: only its own plate is that of the pressed picture.
    for (std::size_t k = 0; k < ui::kLongBar; ++k) {
        const ui::PixelImage down = parts->bar(width, k);
        for (std::size_t other = 0; other < ui::kLongBar; ++other) {
            const std::int32_t x = (places.left(other) + places.right(other)) / 2;
            CAPTURE(k, other);
            CHECK(down.at(x, foot) == (k == other ? 15 : 12));
        }
    }
    // Pictures that are missing or have another size: no long bar.
    CHECK_FALSE(ui::BarParts::from(nullptr, pressed, at));
    CHECK_FALSE(ui::BarParts::from(filled({320, 200}, metal).get(), pressed, at));
    pressed[4].reset();
    CHECK_FALSE(ui::BarParts::from(frame.get(), pressed, at));
}

namespace {

// The long bar of a frame whose pixels `colour` gives; `down` gives those of the buttons held down.
std::shared_ptr<const ui::BarParts> parts_of(auto&& colour, auto&& down) {
    std::array<std::shared_ptr<const render::Sprite>, ui::kPaintedBar> pressed;
    std::array<render::Point, ui::kPaintedBar> at;
    for (std::size_t k = 0; k < pressed.size(); ++k) {
        at.at(k) = {k < 3 ? 0 : 306, 425};
        pressed.at(k) = filled({k < 3 ? 239 : 237, 52},
                               [&, k](std::int32_t x, std::int32_t y) { return down(x + at.at(k).x, y + at.at(k).y); });
    }
    return ui::BarParts::from(filled({640, 480}, colour).get(), pressed, at);
}
std::shared_ptr<const ui::BarParts> parts_of(auto&& colour) {
    return parts_of(colour, colour);
}

}  // namespace

TEST_CASE("long bar: the ribs run evenly from joint to joint, whatever the painted ones do", "[ui][galaxy][map_bar]") {
    // Each button has ribs as far apart as the painted ones, and one column that is far too bright.
    struct Ribs {
        std::int32_t left;
        double step, first;
    };
    constexpr std::array<Ribs, ui::kPaintedBar> kPaintedRibs{{{4, 4.64, 16.0},
                                                              {82, 4.70, 95.92},
                                                              {158, 4.67, 171.31},
                                                              {308, 4.75, 321.55},
                                                              {384, 4.78, 396.78},
                                                              {460, 4.62, 473.08}}};
    const auto ribs = [&](std::int32_t x, std::int32_t) {
        std::size_t k = 0;
        while (k + 1 < kPaintedRibs.size() && x >= kPaintedRibs.at(k + 1).left) {
            ++k;
        }
        const Ribs& r = kPaintedRibs.at(k);
        const double turn = 2 * std::numbers::pi * (x - r.first) / r.step;
        return x - r.left == 40 ? 28 : static_cast<int>(std::lround(15 - 5 * std::cos(turn)));
    };
    const auto parts = parts_of(ribs);
    REQUIRE(parts);
    const std::int32_t width = GENERATE(840, 854, 960, 1146, 1280, 1706);
    const ui::PixelImage bar = parts->bar(width);
    const ui::LongBar places{width};
    for (std::size_t k = 0; k < ui::kLongBar; ++k) {
        for (const std::int32_t row : {456, 462, 470}) {
            CAPTURE(width, k, row);
            const auto at = [&](std::int32_t x) { return bar.at(x, row - ui::kBarRow); };
            std::vector<std::int32_t> dark;
            for (std::int32_t x = places.left(k) + 14; x < places.right(k) - 12; ++x) {
                REQUIRE(at(x) <= 22);  // the bright column is nowhere
                if (at(x) <= 12 && at(x) < at(x - 1) && at(x) <= at(x + 1)) {
                    dark.push_back(x);
                }
            }
            // One rib after the other without a gap or a double one, each as deep as painted.
            REQUIRE(dark.size() >= 8);
            CHECK(dark.front() - places.left(k) <= 20);
            CHECK(places.right(k) - dark.back() <= 20);
            for (std::size_t i = 0; i + 1 < dark.size(); ++i) {
                const std::int32_t step = dark[i + 1] - dark[i];
                CAPTURE(dark[i], step);
                CHECK(step >= 4);
                CHECK(step <= 5);
                std::int32_t bright = 0;
                for (std::int32_t x = dark[i]; x < dark[i + 1]; ++x) {
                    bright = std::max<std::int32_t>(bright, at(x));
                }
                CHECK(bright - std::max(at(dark[i]), at(dark[i + 1])) >= 6);
            }
        }
    }
}

TEST_CASE("long bar: the lamps of a button held down keep their shape and even distances", "[ui][galaxy][map_bar]") {
    // Three lamps in each painted button, eleven columns wide, on a ground that is no grey.
    constexpr std::array<std::array<std::int32_t, 2>, ui::kPaintedBar> kEnds{
        {{32, 71}, {106, 145}, {180, 217}, {325, 364}, {399, 438}, {472, 511}}};
    constexpr std::int32_t kReach = 5, kGround = 100, kLit = 200;
    const auto metal = [](std::int32_t, std::int32_t) { return 14; };
    const auto lit = [&](std::int32_t x, std::int32_t y) {
        std::int32_t near = 640;
        for (const auto& e : kEnds) {
            near = std::min({near, std::abs(x - e[0]), std::abs(x - (e[0] + e[1]) / 2), std::abs(x - e[1])});
        }
        return y < 444 || y >= 448 ? 14 : near <= kReach ? kLit - near : kGround;
    };
    const auto parts = parts_of(metal, lit);
    REQUIRE(parts);
    const std::int32_t width = GENERATE(840, 854, 960, 1146, 1280, 1706);
    const ui::LongBar places{width};
    for (std::size_t k = 0; k < ui::kLongBar; ++k) {
        const ui::PixelImage bar = parts->bar(width, k);
        for (std::int32_t row = 444; row < 448; ++row) {
            CAPTURE(width, k, row);
            const auto at = [&](std::int32_t x) { return bar.at(x, row - ui::kBarRow); };
            std::vector<std::int32_t> lamps;
            for (std::int32_t x = places.left(k); x < places.right(k); ++x) {
                if (at(x) == kLit) {
                    lamps.push_back(x);
                }
            }
            REQUIRE(lamps.size() >= 3);
            for (std::size_t i = 0; i < lamps.size(); ++i) {
                for (std::int32_t d = 1; d <= kReach; ++d) {
                    CHECK(at(lamps[i] - d) == kLit - d);
                    CHECK(at(lamps[i] + d) == kLit - d);
                }
                if (i + 1 < lamps.size()) {
                    const std::int32_t step = lamps[i + 1] - lamps[i];
                    CHECK(step >= 18);
                    CHECK(step <= 26);
                    CHECK(std::abs(step - (lamps[1] - lamps[0])) <= 1);
                    for (std::int32_t x = lamps[i] + kReach + 1; x < lamps[i + 1] - kReach; ++x) {
                        CHECK(at(x) == kGround);
                    }
                }
            }
        }
    }
}

namespace {

// The chosen sample (#2626) as its own drawing program shows it on even metal of brightness 24: for each word its
// width and a fingerprint of its dots (FNV-1a, row by row), and its first column on the bars of 1138 and 640 columns.
struct Sample {
    std::int32_t wide;
    std::uint32_t dots;
    std::int32_t x;
};
constexpr std::array<Sample, ui::kLongBar> kLongWords{{{64, 0xA9F75823U, 38},
                                                       {64, 0x26556068U, 155},
                                                       {51, 0x42EA3592U, 280},
                                                       {52, 0x2893A7E7U, 398},
                                                       {63, 0x72ACBE56U, 585},
                                                       {48, 0x163DC55DU, 710},
                                                       {34, 0x05F1CECAU, 836},
                                                       {48, 0x2D3D8099U, 947}}};
constexpr std::array<Sample, ui::kPaintedBar> kSmallWords{{{64, 0xAA420527U, 18},
                                                           {64, 0x15C9D0F1U, 92},
                                                           {52, 0x9595CC7FU, 172},
                                                           {63, 0x734F213DU, 315},
                                                           {47, 0x7ABCB03DU, 397},
                                                           {34, 0x25A579C3U, 478}}};
// ZOOM stands on metal of its own: the same, on that metal.
constexpr Sample kZoomWord{42, 0x0818286AU, 250};
constexpr std::int32_t kEven = 24, kPaint = 5;

// FNV-1a over the dots of `area`, row by row; `dot` gives a dot by column and row.
std::uint32_t fingerprint(render::Rect area, auto&& dot) {
    std::uint32_t out = 2166136261U;
    for (std::int32_t y = area.y; y < area.y + area.h; ++y) {
        for (std::int32_t x = area.x; x < area.x + area.w; ++x) {
            out = (out ^ static_cast<std::uint32_t>(dot(x, y))) * 16777619U;
        }
    }
    return out;
}

// The columns of the words in the nine rows from `top`, between `from` and `to`: runs of columns with ink, a run ending
// where seven columns in a row are bare metal.
std::vector<std::array<std::int32_t, 2>> words_in(std::int32_t from, std::int32_t to, std::int32_t top, auto&& dot) {
    std::vector<std::array<std::int32_t, 2>> out;
    for (std::int32_t x = from; x < to; ++x) {
        bool ink = false;
        for (std::int32_t y = top; y < top + 9; ++y) {
            ink = ink || dot(x, y) != kEven;
        }
        if (!ink) {
            continue;
        }
        if (out.empty() || x - out.back()[1] > 7) {
            out.push_back({x, x});
        }
        out.back()[1] = x;
    }
    return out;
}

// A frame of even metal with a dark patch wherever a painted word is.
std::int32_t painted(std::int32_t x, std::int32_t y) {
    constexpr std::array<std::array<std::int32_t, 2>, ui::kPaintedBar> kPlates{
        {{17, 80}, {91, 155}, {172, 225}, {315, 378}, {394, 449}, {478, 517}}};
    const bool word = y >= 442 && y < 451 &&
                      std::ranges::any_of(kPlates, [x](const auto& p) { return x >= p[0] + 3 && x < p[1] - 3; });
    return word ? kPaint : kEven;
}

}  // namespace

TEST_CASE("long bar: the words are those of the chosen sample, dot for dot", "[ui][galaxy][map_bar]") {
    const auto parts = parts_of([](std::int32_t, std::int32_t) { return kEven; });
    REQUIRE(parts);
    const std::int32_t width = GENERATE(840, 1138, 1706);
    for (std::size_t held = 0; held <= ui::kLongBar; ++held) {
        const bool any = held < ui::kLongBar;
        const ui::PixelImage bar = parts->bar(width, any ? std::optional(held) : std::nullopt);
        const auto dot = [&](std::int32_t x, std::int32_t y) { return bar.at(x, y - ui::kBarRow); };
        const ui::LongBar places{width};
        for (std::size_t k = 0; k < ui::kLongBar; ++k) {
            CAPTURE(width, held, k);
            const std::int32_t top = 442 + (held == k ? 7 : 0);
            const auto found = words_in(places.left(k), places.right(k), top, dot);
            REQUIRE(found.size() == 1);
            CHECK(found[0][1] - found[0][0] + 1 == kLongWords.at(k).wide);
            CHECK(fingerprint({found[0][0], top, kLongWords.at(k).wide, 9}, dot) == kLongWords.at(k).dots);
            if (width == 1138) {
                CHECK(found[0][0] == kLongWords.at(k).x);
            }
        }
    }
}

TEST_CASE("the Remake writes the sample's words on the six buttons; Classic keeps the picture",
          "[ui][galaxy][map_bar]") {
    auto art = std::make_shared<ui::GalaxyMapArt>();
    art->frame = filled({640, 480}, painted);
    // The pictures of the six buttons held down: the same metal, the word of the button seven rows lower.
    constexpr std::array<std::size_t, ui::kPaintedBar> kPictures{2, 3, 4, 7, 8, 9};
    for (std::size_t k = 0; k < ui::kPaintedBar; ++k) {
        const std::int32_t corner = k < 3 ? 0 : 306;
        art->pressed.at(kPictures.at(k)) = filled(
            {k < 3 ? 239 : 237, 52}, [corner](std::int32_t x, std::int32_t y) { return painted(x + corner, y + 425); });
    }
    const auto make = [&](bool remake, render::Size canvas) {
        auto map = std::make_unique<ui::GalaxyMapScreen>(galaxy(), ui::MapViewport::whole_galaxy(30, 3), art);
        map->set_canvas(canvas);
        map->set_colonies_handler([] { return ui::Transition::stay(); });
        map->set_planets_handler([] { return ui::Transition::stay(); });
        map->set_fleets_handler([] { return ui::Transition::stay(); });
        map->set_leaders_handler([] { return ui::Transition::stay(); });
        map->set_diplomacy_handler([] { return ui::Transition::stay(); });
        map->set_info_handler([] { return ui::Transition::stay(); });
        if (remake) {
            map->set_bar_buttons({.shown = [] { return true; }});
        }
        return map;
    };

    SECTION("Classic draws the painted words as they are") {
        const auto map = make(false, {640, 480});
        ui::Surface surface;
        map->draw(surface);
        for (std::int32_t y = 440; y < 460; ++y) {
            for (std::int32_t x = 0; x < 540; ++x) {
                CAPTURE(x, y);
                REQUIRE(surface.pixels().at({x, y}) == painted(x, y));
            }
        }
        for (const ui::HeldButton& b : map->held_buttons()) {
            for (std::size_t k = 0; k < ui::kPaintedBar; ++k) {
                if (b.field == kOriginal.at(k)) {
                    CHECK(b.picture == art->pressed.at(kPictures.at(k)).get());
                }
            }
        }
    }

    SECTION("the Remake draws the sample, at the original's size and on a window between it and 16:9") {
        const std::int32_t width = GENERATE(640, 768, 800);
        const auto map = make(true, {width, 480});
        ui::Surface surface;
        surface.set_width(width);
        map->draw(surface);
        const auto dot = [&](std::int32_t x, std::int32_t y) {
            return static_cast<std::int32_t>(surface.pixels().at({x, y}));
        };
        const MapLayout layout = MapLayout::for_width(width);
        const std::int32_t zoom = layout.shift({249, 445});
        const auto left = words_in(0, 240 + zoom, 442, dot);
        const auto right = words_in(300 + zoom, 540 + layout.extra(), 442, dot);
        REQUIRE(left.size() == 3);
        REQUIRE(right.size() == 3);
        for (std::size_t k = 0; k < ui::kPaintedBar; ++k) {
            CAPTURE(width, k);
            const auto& word = k < 3 ? left[k] : right[k - 3];
            CHECK(word[1] - word[0] + 1 == kSmallWords.at(k).wide);
            CHECK(fingerprint({word[0], 442, kSmallWords.at(k).wide, 9}, dot) == kSmallWords.at(k).dots);
            if (width == 640) {
                CHECK(word[0] == kSmallWords.at(k).x);
            }
        }
        CHECK(fingerprint({kZoomWord.x + zoom, 445, kZoomWord.wide, 8}, dot) == kZoomWord.dots);
    }

    SECTION("a button held down has the sample's words, its own seven rows lower") {
        const auto map = make(true, {640, 480});
        ui::Surface surface;
        map->draw(surface);
        const std::vector<ui::HeldButton> buttons = map->held_buttons();
        for (std::size_t k = 0; k < ui::kPaintedBar; ++k) {
            const auto b = std::ranges::find(buttons, kOriginal.at(k), &ui::HeldButton::field);
            REQUIRE(b != buttons.end());
            REQUIRE(b->picture != nullptr);
            const ui::PixelImage down = ui::to_pixels(*b->picture);
            const auto dot = [&](std::int32_t x, std::int32_t y) {
                return static_cast<std::int32_t>(down.at(x - b->at.x, y - b->at.y));
            };
            for (std::size_t n = k < 3 ? 0 : 3; n < (k < 3 ? 3U : 6U); ++n) {
                CAPTURE(k, n);
                const std::int32_t top = 442 + (n == k ? 7 : 0);
                const Sample& word = kSmallWords.at(n);
                CHECK(fingerprint({word.x, top, word.wide, 9}, dot) == word.dots);
            }
        }
    }

    SECTION("loading new icons keeps the words, and the art as loaded stays") {
        const auto map = make(true, {640, 480});
        map->set_art(art);
        ui::Surface surface;
        map->draw(surface);
        const auto dot = [&](std::int32_t x, std::int32_t y) {
            return static_cast<std::int32_t>(surface.pixels().at({x, y}));
        };
        const Sample& word = kSmallWords[0];
        CHECK(fingerprint({word.x, 442, word.wide, 9}, dot) == word.dots);
        CHECK(ui::to_pixels(*art->frame).at(20, 446) == kPaint);
    }
}
