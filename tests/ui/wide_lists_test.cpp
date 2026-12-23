// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colonies list and the planets list on a canvas wider than the original's 640 columns (#164): the columns fill the
// width, every click area is where its part is drawn, and 640 columns are the original. Synthetic data only.
#include "openmoo2/ui/wide_lists.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/list_map_box.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tooltips.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

constexpr std::array<std::int32_t, 4> kWidths{640, 854, 1120, 1280};

// A one-colour picture.
std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w * h), colour);
    return s;
}

// Every column of the picture has a colour of its own in turn: 1 + x % 200.
std::shared_ptr<const render::Sprite> striped_background() {
    auto s = std::make_shared<render::Sprite>(*block(640, 480, 0));
    for (std::size_t i = 0; i < s->bytes.size(); ++i) {
        s->bytes[i] = static_cast<std::uint8_t>(1 + i % 640 % 200);
    }
    return s;
}

// Mouse events at a canvas position.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}
// Input events for the screen under test.
ui::InputEvent press(render::Point at) {
    return mouse(ui::InputEvent::Type::mouse_down, at);
}

// Pressed and let go: the buttons act on the release (docs/re/input-fields.md).
void click(ui::ScreenStack& stack, const ui::InputEvent& down) {
    stack.handle(down);
    ui::InputEvent up = down;
    up.type = ui::InputEvent::Type::mouse_up;
    stack.handle(up);
}

// Views and art of the two lists with made-up rows.
sim::ColoniesListView colonies() {
    sim::ColoniesListView view;
    for (std::uint16_t i = 0; i < 12; ++i) {
        sim::ColoniesListRow r;
        r.colony = static_cast<std::uint16_t>(100 + i);
        r.planet_name = std::string(1, static_cast<char>('A' + i)) + " I";
        r.item = -2;
        r.buyable = true;
        r.population = static_cast<std::uint8_t>(i);
        r.view.pops = {{.race = 0, .job = 0}, {.race = 0, .job = 1}, {.race = 0, .job = 2}};
        view.rows.push_back(r);
    }
    view.stars.push_back({.x = 0, .y = 0});
    view.stars.push_back({.x = 300, .y = 200});
    return view;
}

// Art of the colonies list, view and art of the planets list.
std::shared_ptr<const ui::ColoniesListArt> colonies_art() {
    auto art = std::make_shared<ui::ColoniesListArt>();
    art->background = striped_background();
    art->return_button = block(85, 26, 206);
    art->scroll_up = block(10, 20, 207);
    art->scroll_down = block(11, 22, 208);
    constexpr std::array<std::int32_t, ui::kSortCount> kButtons{50, 78, 42, 63, 66, 86, 36};
    for (std::size_t i = 0; i < ui::kSortCount; ++i) {
        art->sort_normal[i] = block(kButtons[i], 24, 209);
        art->sort_selected[i] = block(kButtons[i], 24, 210);
    }
    for (std::size_t i = 0; i < ui::kListRows; ++i) {
        art->buy[i] = block(19, 29, 211);
        art->buy_locked[i] = block(19, 29, 212);
    }
    for (std::size_t race = 0; race < 13; ++race) {
        for (std::size_t job = 0; job < 3; ++job) {
            art->race_icons[race * 13 + 2 * job + 1] = block(28, 28, static_cast<std::uint8_t>(220 + job));
        }
    }
    return art;
}

sim::PlanetsListView planets() {
    sim::PlanetsListView view;
    for (std::size_t i = 0; i < 20; ++i) {
        sim::PlanetsListPlanet p;
        p.planet = static_cast<std::uint16_t>(i);
        p.star = static_cast<std::uint16_t>(i % 2);
        p.climate = static_cast<std::uint8_t>(i % 10);
        p.food = 1;
        p.richness = 2;
        p.in_range = true;
        view.planets.push_back(p);
    }
    sim::PlanetsMapStar star;
    star.x = 100;
    star.y = 100;
    view.stars.push_back(star);
    star.x = 300;
    star.y = 200;
    view.stars.push_back(star);
    return view;
}

std::shared_ptr<const ui::PlanetsListArt> planets_art() {
    auto art = std::make_shared<ui::PlanetsListArt>();
    art->background = striped_background();
    art->return_button = block(160, 22, 206);
    art->up = block(10, 20, 207);
    art->down = block(11, 22, 208);
    for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
        art->sort_normal[i] = block(50, 20, 209);
        art->sort_selected[i] = block(50, 20, 210);
    }
    for (std::size_t i = 0; i < ui::kPlanetFilterCount; ++i) {
        art->filter_off[i] = block(180, 20, 211);
        art->filter_on[i] = block(180, 20, 212);
    }
    return art;
}

// The leftmost and the rightmost pixel of a colour in a row; nothing when it is not there.
std::optional<std::array<std::int32_t, 2>> span_of(const ui::Surface& s, std::int32_t y, std::uint8_t colour) {
    std::optional<std::array<std::int32_t, 2>> out;
    for (std::int32_t x = 0; x < s.width(); ++x) {
        if (s.pixels().at({x, y}) == colour) {
            out = out ? std::array{(*out)[0], x} : std::array{x, x};
        }
    }
    return out;
}

// The help areas of the wide screen are the original's, moved with their parts.
void check_help(const ui::ScreenHelp& wide, const ui::ScreenHelp& original, std::int32_t width) {
    REQUIRE(wide.areas.size() == original.areas.size());
    for (std::size_t i = 0; i < wide.areas.size(); ++i) {
        CAPTURE(width, i);
        const ui::HelpArea& a = wide.areas[i];
        CHECK(a.record == original.areas[i].record);
        CHECK(a.y1 == original.areas[i].y1);
        CHECK(a.y2 == original.areas[i].y2);
        CHECK(a.x2 - a.x1 >= original.areas[i].x2 - original.areas[i].x1);
        CHECK(a.x1 >= original.areas[i].x1);
        CHECK(a.x2 < width);
        // Areas that did not overlap still do not.
        for (std::size_t k = 0; k < i; ++k) {
            const ui::HelpArea& b = wide.areas[k];
            const auto apart = [](const ui::HelpArea& p, const ui::HelpArea& q) {
                return p.x2 < q.x1 || q.x2 < p.x1 || p.y2 < q.y1 || q.y2 < p.y1;
            };
            CHECK(apart(a, b) == apart(original.areas[i], original.areas[k]));
        }
    }
}

}  // namespace

TEST_CASE("wide lists: 640 columns are the original's layout", "[ui][wide]") {
    const auto c = ui::ColoniesListLayout::for_width(640);
    CHECK(c.extra() == 0);
    CHECK(c.columns.empty());
    CHECK(std::ranges::equal(c.pop_x, ui::kListPopX));
    CHECK(std::ranges::equal(c.pop_limit, ui::kListPopLimit));
    CHECK(ui::list_queue_field(3, c) == ui::list_queue_field(3));
    CHECK(ui::PlanetsListLayout::for_width(640).extra() == 0);
    CHECK(ui::PlanetsListLayout::for_width(640).columns.empty());
    CHECK(ui::ColoniesListLayout::for_width(200).width == 640);
    CHECK(ui::PlanetsListLayout::for_width(855).width == 854);
    CHECK(c.help().areas == ui::help::colonies().areas);
    CHECK(ui::PlanetsListLayout{}.help().areas == ui::help::planets().areas);
}

TEST_CASE("wide lists: the pictures fill every width without a gap", "[ui][wide]") {
    const auto picture = striped_background();
    for (std::int32_t width = 640; width <= 1280; width += 2) {
        CAPTURE(width);
        const auto c = ui::ColoniesListLayout::for_width(width);
        const auto p = ui::PlanetsListLayout::for_width(width);
        for (const auto& bands : {c.bands(), p.bands()}) {
            std::int32_t next = 0;
            for (const ui::PictureBand& band : bands) {
                REQUIRE(band.top == next);
                next = band.bottom;
                std::int32_t at = 0;
                std::int32_t sum = 640;
                for (const ui::ColumnInsert& i : band.inserts) {
                    REQUIRE(i.at >= at);
                    REQUIRE(i.count >= 0);
                    REQUIRE(i.length >= 1);
                    REQUIRE(i.from >= 0);
                    REQUIRE(i.from + i.length <= 640);
                    at = i.at;
                    sum += i.count;
                }
                REQUIRE(sum == width);
                REQUIRE(ui::inserted_columns(band.inserts).size() == static_cast<std::size_t>(width));
            }
            REQUIRE(next == 480);
        }
    }
    const auto layout = ui::ColoniesListLayout::for_width(854);
    const render::Framebuffer8 wide = ui::make_wide_picture(*picture, layout.bands(), 854);
    CHECK(wide.width() == 854);
    CHECK(wide.at({0, 100}) == 1);
    CHECK(wide.at({853, 100}) == 1 + 639 % 200);
    CHECK(wide.at({853, 479}) == 1 + 639 % 200);
}

TEST_CASE("wide lists: columns follow each other and no original one gets smaller", "[ui][wide]") {
    for (std::int32_t width = 642; width <= 1280; width += 2) {
        CAPTURE(width);
        const auto c = ui::ColoniesListLayout::for_width(width);
        CHECK(c.name_growth >= 0);
        CHECK(c.queue_growth >= 0);
        for (std::size_t job = 0; job < 3; ++job) {
            CHECK(c.pop_limit[job] - c.pop_x[job] >= ui::kListPopLimit[job] - ui::kListPopX[job]);
            CHECK(c.pop_x[job] >= ui::kListPopX[job]);
        }
        std::int32_t x = c.pop_limit[2] - 2;
        for (const auto& column : c.columns) {
            CHECK(column.x == x);
            x += column.w;
        }
        CHECK(x == c.queue_x - 2);
        CHECK(c.queue_x + ui::kListQueueField.w + c.queue_growth <= ui::kListBuyX + c.extra());

        const auto p = ui::PlanetsListLayout::for_width(width);
        x = 416 + std::accumulate(p.growth.begin(), p.growth.end(), 0);
        for (const auto& column : p.columns) {
            CHECK(column.x == x);
            x += column.w;
        }
        CHECK(x == 416 + p.extra());
        CHECK(std::ranges::all_of(p.growth, [](std::int32_t g) { return g >= 0; }));
    }
    CHECK(ui::ColoniesListLayout::for_width(854).columns.size() == 5);
    CHECK(ui::ColoniesListLayout::for_width(1120).columns.size() == 7);
    CHECK(ui::PlanetsListLayout::for_width(854).columns.size() == 3);
}

TEST_CASE("wide lists: the help areas move with what they explain", "[ui][wide]") {
    for (const std::int32_t width : kWidths) {
        check_help(ui::ColoniesListLayout::for_width(width).help(), ui::help::colonies(), width);
        check_help(ui::PlanetsListLayout::for_width(width).help(), ui::help::planets(), width);
    }
}

TEST_CASE("wide colonies list: every part is clicked where it is drawn", "[ui][colonies][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        std::vector<std::uint16_t> opened;
        auto screen = std::make_unique<ui::ColoniesListScreen>(colonies(), colonies_art(), [&](std::uint16_t colony) {
            opened.push_back(colony);
            return ui::Transition::stay();
        });
        ui::ColoniesListScreen& list = *screen;
        ui::ScreenStack stack;
        stack.set_canvas_width(width);
        stack.push(std::move(screen));
        ui::Surface s;
        stack.draw(s);
        REQUIRE(s.width() == width);
        const ui::ColoniesListLayout& layout = list.layout();
        REQUIRE(layout.width == width);

        // The job columns: the first colonist stands at the column's start, the click area is the whole column.
        for (std::uint8_t job = 0; job < 3; ++job) {
            const auto icon = span_of(s, ui::kListRowTop + 5, static_cast<std::uint8_t>(220 + job));
            REQUIRE(icon);
            CHECK((*icon)[0] == layout.pop_x[job]);
            CHECK(ui::list_job_field(0, job, layout).contains({(*icon)[0] + 14, 45}));
        }
        // BUY, the scroll arrows, the sort buttons and RETURN.
        const auto buy = span_of(s, ui::kListBuyY[0] + 10, 211);
        REQUIRE(buy);
        CHECK((*buy)[1] < width - 20);
        CHECK((*buy)[0] == ui::kListBuyX + width - 640);
        const std::size_t first = list.state().first;
        const auto up = span_of(s, 25, 207);
        REQUIRE(up);
        click(stack, press({(*up)[0] + 3, 25}));
        CHECK(list.state().first == first - 1);
        const auto down = span_of(s, 330, 208);
        REQUIRE(down);
        click(stack, press({(*down)[0] + 3, 330}));
        CHECK(list.state().first == first);
        stack.handle(press({ui::kListBarField.x + width - 640 + 2, ui::kListBarField.y}));
        CHECK(list.state().first == 0);
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, {ui::kListBarField.x + width - 640 + 2, 311}));
        CHECK(list.state().first == first);
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, {100, 311}));
        for (std::size_t b = 0; b < ui::kSortCount; ++b) {
            const std::int32_t x = layout.sort_x(b);
            CHECK(s.pixels().at({x + 10, 455}) >= 209);
            CHECK(s.pixels().at({x - 1, 455}) < 209);
            click(stack, press({x + 2, 455}));
            CHECK(static_cast<std::size_t>(list.state().sort) == b);
        }
        // The name opens the colony, also in the part the column gained.
        click(stack, press({60 + layout.name_growth, 45}));
        CHECK(opened.size() == 1);
        // A star of the map.
        const render::Point star = ui::list_map_star_at(list.view(), 1);
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, {star.x + width - 640, star.y}));
        stack.draw(s);
        const auto back = span_of(s, 455, 206);
        REQUIRE(back);
        CHECK((*back)[1] < width);
        if (width > 640) {
            click(stack, press({540, 455}));  // where RETURN was
            CHECK(stack.size() == 1);
        }
        click(stack, press({(*back)[0] + 5, 455}));
        CHECK(stack.empty());
    }
}

TEST_CASE("wide colonies list: a colonist is carried to every job column and to a name", "[ui][colonies][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        std::vector<std::int8_t> jobs;
        const auto art = colonies_art();
        ui::ColoniesListScreen list(colonies(), art, nullptr);
        openmoo2::test::walk_held(list);
        list.set_canvas_width(width);
        list.set_colonist_handlers(
            {.pick_up = [&](ui::CarriedColonists) -> std::optional<ui::ColoniesListScreen::Update> {
                 return ui::ColoniesListScreen::Update{.view = colonies(), .art = art};
             },
             .drop =
                 [&](ui::CarriedColonists, std::uint16_t to, std::int8_t job,
                     const ui::ColoniesListScreen::ColonistHandlers::Done& done) {
                     CHECK(to == 103);  // the second visible row: the list opens scrolled by two
                     jobs.push_back(job);
                     done(std::nullopt);
                     return ui::Transition::stay();
                 },
             .notice = [](std::size_t) { return ui::Transition::stay(); }});
        const auto& layout = list.layout();
        const std::int32_t second_row = ui::list_job_field(1, 0, layout).y + 10;
        for (std::uint8_t job = 0; job < 3; ++job) {
            const render::Rect field = ui::list_job_field(0, job, layout);
            list.handle(press({field.x + 10, field.y + 10}));
            REQUIRE(list.state().carried);
            const render::Rect goal = ui::list_job_field(1, static_cast<std::uint8_t>(2 - job), layout);
            list.handle(press({goal.x + goal.w - 2, second_row}));
            CHECK_FALSE(list.state().carried);
        }
        list.handle(press({layout.pop_x[0] + 10, 45}));
        list.handle(press({ui::list_name_field(1, layout).x + 60 + layout.name_growth, second_row}));
        CHECK(jobs == std::vector<std::int8_t>{2, 1, 0, sim::kKeepJob});
    }
}

TEST_CASE("wide colonies list: the tooltips name the added columns", "[ui][colonies][wide]") {
    sim::ColoniesListView view = colonies();
    view.rows[0].population = 4;
    view.rows[0].max_population = 9;
    view.rows[0].growth = 55;
    view.rows[0].morale = -2;
    ui::ColoniesListState state;
    state.order = {0};
    const auto layout = ui::ColoniesListLayout::for_width(1280);
    const auto at = [&](ui::ColonyColumn what) {
        const auto* c = layout.column(what);
        REQUIRE(c != nullptr);
        return render::Point{c->x + c->w / 2, 45};
    };
    const auto text = [&](ui::ColonyColumn what, Language language) {
        return ui::colonies_list_tooltip(at(what), state, view, language, layout);
    };
    CHECK(text(ui::ColonyColumn::population, Language::english) == "Population: 4 of at most 9\nGrowth: +55k a turn");
    CHECK(text(ui::ColonyColumn::morale, Language::english) == "Morale: -10%");
    CHECK(text(ui::ColonyColumn::morale, Language::german) == "Moral: -10%");
    CHECK(text(ui::ColonyColumn::science, Language::english) ==
          ui::production_line(view.rows[0].view, 2, Language::english));
    CHECK(ui::colonies_list_tooltip({layout.pop_x[1] + 5, 45}, state, view, Language::english, layout)
              .starts_with("Workers"));
}

TEST_CASE("wide planets list: every part is clicked where it is drawn", "[ui][planets][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        auto screen = std::make_unique<ui::PlanetsListScreen>(planets(), planets_art());
        ui::PlanetsListScreen& list = *screen;
        ui::ScreenStack stack;
        stack.set_canvas_width(width);
        stack.push(std::move(screen));
        ui::Surface s;
        stack.draw(s);
        REQUIRE(s.width() == width);
        const std::int32_t dx = width - 640;

        // A row reacts up to the table's end.
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, {ui::kPlanetFieldRight + dx, 60}));
        CHECK(list.state().hover_row == 0);
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, {ui::kPlanetFieldRight + dx + 5, 5}));
        CHECK(list.state().hover_row == -1);

        const auto down = span_of(s, ui::kPlanetDownAt.y + 5, 208);
        REQUIRE(down);
        CHECK((*down)[0] == ui::kPlanetDownAt.x + dx);
        click(stack, press({(*down)[0] + 3, ui::kPlanetDownAt.y + 5}));
        CHECK(list.state().first == 1);
        const auto up = span_of(s, ui::kPlanetUpAt.y + 5, 207);
        REQUIRE(up);
        click(stack, press({(*up)[0] + 3, ui::kPlanetUpAt.y + 5}));
        CHECK(list.state().first == 0);

        for (std::size_t b = 0; b < sim::kPlanetsSortCount; ++b) {
            click(stack, press({ui::kPlanetSortX[b] + dx + 5, ui::kPlanetSortY + 5}));
            CHECK(static_cast<std::size_t>(list.state().sort) == b);
        }
        const auto filter = span_of(s, ui::kPlanetFilterY[2] + 5, 211);
        REQUIRE(filter);
        CHECK_FALSE(list.state().filters.non_hostile);
        click(stack, press({(*filter)[0] + 5, ui::kPlanetFilterY[2] + 5}));
        CHECK(list.state().filters.non_hostile);

        const render::Point star = ui::map_star_at(planets(), 1);
        click(stack, press({star.x + dx, star.y}));
        CHECK(list.state().scanned_star == 1);

        const auto back = span_of(s, ui::kPlanetReturnAt.y + 5, 206);
        REQUIRE(back);
        CHECK((*back)[1] < width);
        click(stack, press({(*back)[0] + 5, ui::kPlanetReturnAt.y + 5}));
        CHECK(stack.empty());
    }
}

TEST_CASE("wide lists: back at 640 columns the picture is the original's again", "[ui][wide]") {
    ui::ScreenStack stack;
    stack.push(std::make_unique<ui::ColoniesListScreen>(colonies(), colonies_art(), nullptr));
    ui::Surface s;
    stack.draw(s);
    const render::Framebuffer8 before = s.pixels();
    const std::set<std::int32_t> widths{854, 960, 1280};
    for (const std::int32_t width : widths) {
        stack.set_canvas_width(width);
        stack.draw(s);
        CHECK(s.width() == width);
    }
    stack.set_canvas_width(640);
    stack.draw(s);
    CHECK(std::ranges::equal(s.pixels().pixels(), before.pixels()));
}

TEST_CASE("width change: the colonies and the planets list", "[ui][wide]") {
    test::check_width_change(
        [] { return std::make_unique<ui::ColoniesListScreen>(colonies(), colonies_art(), nullptr); });
    test::check_width_change([] { return std::make_unique<ui::PlanetsListScreen>(planets(), planets_art()); });
}
