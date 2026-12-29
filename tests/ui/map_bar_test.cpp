// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// DESIGN and CODEX in the bottom bar of the galaxy map (#1892): where they are, what they do, and where they are not.
#include "openmoo2/ui/map_bar.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/help_areas.hpp"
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

TEST_CASE("map bar: the light covers each slanted button up to its joints, at every size (#2432)",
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
    for (std::size_t k = 0; k < count; ++k) {
        shapes.push_back(l.bar_shape(k));
        const MapLayout::BarShape& s = shapes.back();
        REQUIRE(s.plate);
        CHECK(s.area.y == ui::kBarButtonTop + l.extra_rows());
        CHECK(s.plate->size.w == s.area.w);
        // From joint to joint in every row, and the dark line of a joint alone between two buttons. Behind the last
        // one of the left side ZOOM stands.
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
            CHECK(last - first + 1 >= 68);
            if (k > 0 && k != count / 2) {
                CAPTURE(k, y, first);
                CHECK_FALSE(inside(shapes[k - 1], first - 1));
                CHECK(inside(shapes[k - 1], first - 2));
            }
        }
    }
    CHECK_FALSE(l.bar_shape(count).plate);
    // The place that is lit is the shape round the field a click counts in.
    std::size_t lit = 0;
    for (const ui::LitPart& part : marks.parts) {
        if (!part.keeps) {
            continue;
        }
        ++lit;
        CHECK(part.only);
        const render::Rect& field = marks.places.at(part.place);
        CHECK(std::ranges::any_of(shapes, [&](const MapLayout::BarShape& s) { return s.area == part.area; }));
        CHECK(render::intersect(field, part.area) == field);
        CHECK(field.w < part.area.w);
    }
    CHECK(lit == (l.long_bar ? 4 : 2));  // FLEETS and INFO, DESIGN and CODEX: what this map has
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
