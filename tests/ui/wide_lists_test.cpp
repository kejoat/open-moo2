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
#include "openmoo2/ui/colony_sorts.hpp"
#include "openmoo2/ui/list_map_box.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/planet_note.hpp"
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
                     const ui::ColoniesListScreen::ColonistHandlers::Done& done, const auto&) {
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
        return ui::colonies_list_tooltip(at(what), state, view, language, language == Language::german ? 1 : 0, layout);
    };
    CHECK(text(ui::ColonyColumn::population, Language::english) == "Population: 4 of at most 9\nGrowth: +55k a turn");
    CHECK(text(ui::ColonyColumn::morale, Language::english) == "Morale: -10%");
    CHECK(text(ui::ColonyColumn::morale, Language::german) == "Moral: -10 %");
    CHECK(text(ui::ColonyColumn::science, Language::english) ==
          ui::production_line(view.rows[0].view, 2, Language::english, 0));
    CHECK(ui::colonies_list_tooltip({layout.pop_x[1] + 5, 45}, state, view, Language::english, 0, layout)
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

// ---- more than 480 rows (#504) ----------------------------------------------------------------------------------

namespace {

constexpr std::array<std::int32_t, 6> kMoreRows{0, 45, 53, 60, 120, 240};

// Every row of the picture has a colour of its own in turn: 1 + y % 200.
render::Sprite ruled_background() {
    render::Sprite s = *block(640, 480, 0);
    for (std::size_t i = 0; i < s.bytes.size(); ++i) {
        s.bytes[i] = static_cast<std::uint8_t>(1 + i / 640 % 200);
    }
    return s;
}

// The height all cuts of a zone give together; the cuts are in order and inside the picture.
std::int32_t height_of(const std::vector<ui::RowInsert>& inserts) {
    std::int32_t at = 0;
    std::int32_t sum = 480;
    for (const ui::RowInsert& i : inserts) {
        REQUIRE(i.before >= at);
        REQUIRE(i.count >= 0);
        REQUIRE(i.first >= 0);
        REQUIRE(i.last <= 480);
        at = i.before;
        sum += i.count;
    }
    return sum;
}

// The topmost and the lowest pixel of a colour in a column of the picture.
std::optional<std::array<std::int32_t, 2>> rows_of(const ui::Surface& s, std::int32_t x, std::uint8_t colour) {
    std::optional<std::array<std::int32_t, 2>> out;
    for (std::int32_t y = 0; y < s.height(); ++y) {
        if (s.pixels().at({x, y}) == colour) {
            out = out ? std::array{(*out)[0], y} : std::array{y, y};
        }
    }
    return out;
}

// Same pixels in both pictures.
bool same(const render::Framebuffer8& a, const render::Framebuffer8& b) {
    return a.size() == b.size() && std::ranges::equal(a.pixels(), b.pixels());
}

// The areas on a taller canvas: the original's, moved down or longer, still apart where they were.
void check_tall_help(const ui::ScreenHelp& tall, const ui::ScreenHelp& wide, std::int32_t more) {
    REQUIRE(tall.areas.size() == wide.areas.size());
    for (std::size_t i = 0; i < tall.areas.size(); ++i) {
        CAPTURE(more, i);
        const ui::HelpArea& a = tall.areas[i];
        CHECK(a.x1 == wide.areas[i].x1);
        CHECK(a.x2 == wide.areas[i].x2);
        CHECK(a.y1 >= wide.areas[i].y1);
        CHECK(a.y2 - a.y1 >= wide.areas[i].y2 - wide.areas[i].y1);
        CHECK(a.y2 < 480 + more);
        for (std::size_t k = 0; k < i; ++k) {
            const auto apart = [](const ui::HelpArea& p, const ui::HelpArea& q) {
                return p.x2 < q.x1 || q.x2 < p.x1 || p.y2 < q.y1 || q.y2 < p.y1;
            };
            CHECK(apart(a, tall.areas[k]) == apart(wide.areas[i], wide.areas[k]));
        }
    }
}

}  // namespace

TEST_CASE("tall lists: 480 rows are the layout and the picture of the wide screen", "[ui][wide][tall]") {
    const render::Sprite picture = ruled_background();
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        const auto c = ui::ColoniesListLayout::for_canvas({width, 480});
        const auto p = ui::PlanetsListLayout::for_canvas({width, 480});
        CHECK(c.rows() == ui::kListRows);
        CHECK(c.bar_height() == ui::kListBarHeight);
        CHECK(p.rows() == ui::kPlanetRows);
        CHECK(p.track() == ui::kPlanetTrackLength);
        CHECK(p.map_box().y == ui::kPlanetMapBox.y);
        CHECK(p.map_box().h == ui::kPlanetMapBox.h);
        for (std::size_t r = 0; r < ui::kListRows; ++r) {
            CHECK(c.buy_y(r) == ui::kListBuyY[r]);
            CHECK(c.buy_picture(r) == r);
        }
        for (std::size_t r = 0; r <= ui::kPlanetRows; ++r) {
            CHECK(p.row_delta(r) == ui::kPlanetRowDelta[r]);
            CHECK(p.content_delta(r) == ui::kPlanetRowDelta[r]);
        }
        CHECK(same(ui::make_colonies_picture(picture, c), ui::make_wide_picture(picture, c.bands(), width)));
        CHECK(same(ui::make_planets_picture(picture, p), ui::make_wide_picture(picture, p.bands(), width)));
        CHECK(c.help().areas == ui::ColoniesListLayout::for_width(width).help().areas);
        CHECK(p.help().areas == ui::PlanetsListLayout::for_width(width).help().areas);
    }
}

TEST_CASE("tall lists: the cuts fill every height, whole lines first", "[ui][wide][tall]") {
    for (std::int32_t more = 0; more <= 240; ++more) {
        CAPTURE(more);
        const auto c = ui::ColoniesListLayout::for_canvas({960, 480 + more});
        CHECK(c.rows() == static_cast<std::size_t>(10 + more / 31));
        REQUIRE(height_of(c.row_inserts()) == 480 + more);
        // The last line ends above the boxes, RETURN stays at the bottom.
        CHECK(ui::kListFieldTop + 31 * static_cast<std::int32_t>(c.rows()) <= 346 + c.boxes_down());

        const auto p = ui::PlanetsListLayout::for_canvas({960, 480 + more});
        CHECK(p.rows() == static_cast<std::size_t>(8 + more / 55));
        REQUIRE(height_of(p.table_inserts()) == 480 + more);
        REQUIRE(height_of(p.bar_inserts()) == 480 + more);
        REQUIRE(height_of(p.panel_inserts()) == 480 + more);
        CHECK(p.row_delta(p.rows()) == 479 + more);
        for (std::size_t r = 0; r + 1 < p.rows(); ++r) {
            const std::int32_t pitch = p.row_delta(r + 1) - p.row_delta(r) - p.row_growth(r);
            CHECK(pitch >= 54);
            CHECK(pitch <= 55);
            CHECK(p.row_growth(r) <= 7);
        }
        const render::Rect box = p.map_box();
        CHECK(box.y >= ui::kPlanetMapBox.y);
        CHECK(box.y + box.h <= ui::kPlanetMapBox.y + ui::kPlanetMapBox.h + more);
        CHECK(box.h <= 142);
    }
}

TEST_CASE("tall lists: a new line of the picture is a copy of an original one", "[ui][wide][tall]") {
    const render::Sprite picture = ruled_background();
    for (const std::int32_t more : kMoreRows) {
        for (const std::int32_t width : kWidths) {
            CAPTURE(more, width);
            const auto c = ui::ColoniesListLayout::for_canvas({width, 480 + more});
            const render::Framebuffer8 colony = ui::make_colonies_picture(picture, c);
            REQUIRE(colony.size() == render::Size{width, 480 + more});
            for (std::int32_t y = 311; y < 311 + c.boxes_down(); ++y) {
                REQUIRE(colony.at({30, y}) == 1 + (280 + (y - 311) % 31) % 200);
            }
            CHECK(colony.at({30, 479 + more}) == 1 + 479 % 200);

            const auto p = ui::PlanetsListLayout::for_canvas({width, 480 + more});
            const render::Framebuffer8 planet = ui::make_planets_picture(picture, p);
            REQUIRE(planet.size() == render::Size{width, 480 + more});
            // The border above every line stands where the line's field begins.
            for (std::size_t r = 1; r < p.rows(); ++r) {
                CAPTURE(r);
                const auto border = std::min(r, ui::kPlanetRows - 1);
                const std::int32_t source = r + 1 == p.rows() ? 419 : 36 + ui::kPlanetRowDelta[border];
                const std::int32_t top = planet.at({30, 36 + p.row_delta(r)});
                CHECK((top == 1 + source % 200 || top == 1 + 420 % 200));  // new lines begin with the border's last row
            }
            // The stripes of the small map (three rows) go on without a step down to its frame.
            const std::int32_t x = 500 + p.extra();
            for (std::int32_t y = 100; y < 133 + more; ++y) {
                REQUIRE((planet.at({x, y}) - 1) % 3 == y % 3);
            }
            CHECK(planet.at({x, 133 + more}) == 1 + 133);
        }
    }
}

TEST_CASE("tall lists: the help areas move with what they explain", "[ui][wide][tall]") {
    for (const std::int32_t width : kWidths) {
        for (const std::int32_t more : kMoreRows) {
            const render::Size canvas{width, 480 + more};
            check_tall_help(ui::ColoniesListLayout::for_canvas(canvas).help(),
                            ui::ColoniesListLayout::for_width(width).help(), more);
            check_tall_help(ui::PlanetsListLayout::for_canvas(canvas).help(),
                            ui::PlanetsListLayout::for_width(width).help(), more);
        }
    }
}

TEST_CASE("tall colonies list: every part is clicked where it is drawn", "[ui][colonies][wide][tall]") {
    for (const std::int32_t width : kWidths) {
        for (const std::int32_t more : kMoreRows) {
            CAPTURE(width, more);
            sim::ColoniesListView view = colonies();
            for (std::uint16_t i = 12; i < 30; ++i) {
                view.rows.push_back(view.rows.front());
                view.rows.back().colony = static_cast<std::uint16_t>(100 + i);
            }
            std::vector<std::uint16_t> opened;
            std::vector<std::uint16_t> bought;
            auto screen = std::make_unique<ui::ColoniesListScreen>(
                view, colonies_art(),
                [&](std::uint16_t colony) {
                    opened.push_back(colony);
                    return ui::Transition::stay();
                },
                [&](std::uint16_t colony) {
                    bought.push_back(colony);
                    return ui::Transition::stay();
                });
            ui::ColoniesListScreen& list = *screen;
            list.set_hidden_features(true);
            ui::ScreenStack stack;
            stack.set_canvas({width, 480 + more});
            stack.push(std::move(screen));
            ui::Surface s;
            stack.draw(s);
            REQUIRE(s.pixels().size() == render::Size{width, 480 + more});
            const ui::ColoniesListLayout& layout = list.layout();
            const std::size_t rows = layout.rows();
            REQUIRE(list.state().first == 30 - rows);  // opens at the end
            const std::int32_t dx = width - 640;

            // Every line: its name opens it, its BUY buys it, also at the corners of the button.
            for (std::size_t r = 0; r < rows; ++r) {
                CAPTURE(r);
                const std::uint16_t colony = view.rows[list.state().order[list.state().first + r]].colony;
                const render::Rect name = ui::list_name_field(r, layout);
                CHECK(s.pixels().at({layout.pop_x[0] + 3, ui::kListRowTop + 31 * static_cast<std::int32_t>(r) + 3}) ==
                      220);
                click(stack, press({name.x + 1, name.y + 1}));
                click(stack, press({name.x + name.w - 1, name.y + name.h - 2}));
                CHECK(opened == std::vector<std::uint16_t>{colony, colony});
                opened.clear();
                const render::Point buy{ui::kListBuyX + dx, layout.buy_y(r)};
                CHECK(s.pixels().at(buy) == 211);
                click(stack, press({buy.x + 1, buy.y + 2}));
                click(stack, press({buy.x + 18, buy.y + 27}));
                CHECK(bought == std::vector<std::uint16_t>{colony, colony});
                bought.clear();
            }

            const auto down = rows_of(s, ui::kListScrollDownAt.x + dx + 3, 208);
            REQUIRE(down);
            const std::int32_t arrow = ui::kListScrollUpAt.x + dx + 3;
            click(stack, press({arrow, ui::kListScrollUpAt.y + 3}));
            CHECK(list.state().first == 29 - rows);
            click(stack, press({arrow, (*down)[1]}));
            CHECK(list.state().first == 30 - rows);
            // The bar to its upper and lower end; a page is what the window shows.
            const std::int32_t bar = ui::kListBarField.x + dx + 2;
            stack.handle(press({bar, ui::kListBarField.y}));
            CHECK(list.state().first == 0);
            stack.handle(mouse(ui::InputEvent::Type::mouse_move, {bar, ui::kListBarField.y + layout.bar_height()}));
            CHECK(list.state().first == 30 - rows);
            stack.handle(mouse(ui::InputEvent::Type::mouse_up, {bar, 60}));
            ui::InputEvent key;
            key.type = ui::InputEvent::Type::key_down;
            key.key = ui::Key::page_up;
            stack.handle(key);
            CHECK(list.state().first == 30 - rows - std::min(rows, 30 - rows));

            for (std::size_t b = 0; b < ui::kSortCount; ++b) {
                const render::Point at{layout.sort_x(b) + 2, 455 + more};
                CHECK(s.pixels().at(at) >= 209);
                click(stack, press(at));
                CHECK(static_cast<std::size_t>(list.state().sort) == b);
            }
            // A star of the small map lies inside the map's box.
            const render::Point star = ui::list_map_star_at(list.view(), 1);
            stack.handle(mouse(ui::InputEvent::Type::mouse_move, {star.x + dx, star.y + layout.map_down()}));
            CHECK(list.state().scanned_star == 1);

            const auto back = span_of(s, 455 + more, 206);
            REQUIRE(back);
            if (more > 40) {
                click(stack, press({(*back)[0] + 5, 455}));  // where RETURN was
                CHECK(stack.size() == 1);
            }
            click(stack, press({(*back)[1], 470 + more}));
            CHECK(stack.empty());
        }
    }
}

TEST_CASE("tall colonies list: the second set of sort buttons and its plate stand at the bottom",
          "[ui][colonies][tall]") {
    ui::ColoniesListScreen list(colonies(), colonies_art(), nullptr);
    list.set_extra_sorts(true);
    list.set_canvas({640, 540});
    const auto plate = [](std::int32_t down) {
        return press({ui::kListSortPlate.x + 4, ui::kListSortPlate.y + 4 + down});
    };
    list.handle(plate(0));
    CHECK_FALSE(list.state().more_sorts);
    list.handle(plate(60));
    CHECK(list.state().more_sorts);
}

TEST_CASE("tall colonies list: the tooltips know the new lines and the lower boxes", "[ui][colonies][tall]") {
    const sim::ColoniesListView view = colonies();
    ui::ColoniesListState state;
    for (std::size_t i = 0; i < view.rows.size(); ++i) {
        state.order.push_back(i);
    }
    state.selected = view.rows.front().colony;
    const auto layout = ui::ColoniesListLayout::for_canvas({640, 542});
    REQUIRE(layout.rows() == 12);
    const auto tip = [&](render::Point at, const ui::ColoniesListLayout& l) {
        return ui::colonies_list_tooltip(at, state, view, Language::english, 0, l);
    };
    CHECK_FALSE(tip({layout.pop_x[1] + 5, 35 + 31 * 11 + 5}, layout).empty());
    CHECK(tip({layout.pop_x[1] + 5, 35 + 31 * 11 + 5}, {}) == tip({layout.pop_x[1] + 5, 35 + 31 * 11 + 67}, layout));
}

TEST_CASE("tall planets list: every part is clicked where it is drawn", "[ui][planets][wide][tall]") {
    for (const std::int32_t width : kWidths) {
        for (const std::int32_t more : kMoreRows) {
            CAPTURE(width, more);
            auto screen = std::make_unique<ui::PlanetsListScreen>(planets(), planets_art());
            ui::PlanetsListScreen& list = *screen;
            ui::ScreenStack stack;
            stack.set_canvas({width, 480 + more});
            stack.push(std::move(screen));
            ui::Surface s;
            stack.draw(s);
            REQUIRE(s.pixels().size() == render::Size{width, 480 + more});
            const ui::PlanetsListLayout& layout = list.layout();
            const auto rows = static_cast<std::int32_t>(layout.rows());
            const std::int32_t dx = width - 640;
            CHECK(list.state().first == 0);

            // Every line reacts from its first to its last row, and none between two lines.
            for (std::size_t r = 0; r < layout.rows(); ++r) {
                CAPTURE(r);
                const std::int32_t top = ui::kPlanetFieldTop + layout.row_delta(r);
                const std::int32_t bottom = ui::kPlanetFieldBottom + layout.row_delta(r) + layout.row_growth(r);
                CHECK(bottom < 470 + more);
                for (const std::int32_t y : {top, bottom}) {
                    stack.handle(mouse(ui::InputEvent::Type::mouse_move, {100, y}));
                    CHECK(list.state().hover_row == static_cast<std::int32_t>(r));
                }
                stack.handle(mouse(ui::InputEvent::Type::mouse_move, {100, bottom + 1}));
                CHECK(list.state().hover_row == -1);
            }

            const render::Point down{ui::kPlanetDownAt.x + dx + 3, ui::kPlanetDownAt.y + more + 5};
            CHECK(s.pixels().at(down) == 208);
            click(stack, press(down));
            CHECK(list.state().first == 1);
            click(stack, press({ui::kPlanetUpAt.x + dx + 3, ui::kPlanetUpAt.y + 5}));
            CHECK(list.state().first == 0);
            // The held bar reaches both ends of the list.
            const std::int32_t bar = ui::kPlanetBarField.x + dx + 5;
            stack.handle(press({bar, ui::kPlanetBarField.y + layout.track()}));
            CHECK(list.state().first == static_cast<std::size_t>(20 - rows));
            stack.handle(mouse(ui::InputEvent::Type::mouse_move, {bar, ui::kPlanetBarField.y}));
            CHECK(list.state().first == 0);
            stack.handle(mouse(ui::InputEvent::Type::mouse_up, {bar, 40}));
            ui::InputEvent key;
            key.type = ui::InputEvent::Type::key_down;
            key.key = ui::Key::page_down;
            stack.handle(key);
            CHECK(list.state().first == static_cast<std::size_t>(std::min(rows, 20 - rows)));

            for (std::size_t b = 0; b < sim::kPlanetsSortCount; ++b) {
                const render::Point at{ui::kPlanetSortX[b] + dx + 5, ui::kPlanetSortY + more + 5};
                CHECK(s.pixels().at(at) >= 209);
                click(stack, press(at));
                CHECK(static_cast<std::size_t>(list.state().sort) == b);
            }
            const render::Point star = ui::map_star_at(planets(), 1, layout.map_box());
            click(stack, press(star));
            CHECK(list.state().scanned_star == 1);
            const render::Point filter{ui::kPlanetFilterX + dx + 5, ui::kPlanetFilterY[2] + more + 5};
            CHECK(s.pixels().at(filter) == 211);
            click(stack, press(filter));
            CHECK(list.state().filters.non_hostile);

            const auto back = span_of(s, ui::kPlanetReturnAt.y + more + 5, 206);
            REQUIRE(back);
            click(stack, press({(*back)[0] + 5, ui::kPlanetReturnAt.y + more + 5}));
            CHECK(stack.empty());
        }
    }
}

TEST_CASE("tall lists: another height while the list is open, and back", "[ui][wide][tall]") {
    const auto check = [](auto make) {
        ui::ScreenStack kept;
        kept.push(make());
        ui::Surface a;
        kept.draw(a);
        const render::Framebuffer8 before = a.pixels();
        for (const std::int32_t height : {525, 540, 600, 720, 480}) {
            CAPTURE(height);
            kept.set_canvas({640, height});
            kept.draw(a);
            ui::ScreenStack fresh;
            fresh.set_canvas({640, height});
            fresh.push(make());
            ui::Surface b;
            fresh.draw(b);
            CHECK(same(a.pixels(), b.pixels()));
        }
        CHECK(same(a.pixels(), before));
    };
    check([] { return std::make_unique<ui::ColoniesListScreen>(colonies(), colonies_art(), nullptr); });
    check([] { return std::make_unique<ui::PlanetsListScreen>(planets(), planets_art()); });
}

TEST_CASE("tall lists: on a canvas beyond the limit they stand in the middle", "[ui][wide][tall]") {
    ui::ScreenStack stack;
    auto screen = std::make_unique<ui::ColoniesListScreen>(colonies(), colonies_art(), nullptr);
    const ui::ColoniesListScreen& list = *screen;
    stack.set_canvas({1280, 900});
    stack.push(std::move(screen));
    CHECK(list.layout().height == ui::kLargestListCanvas.h);
    CHECK(stack.picture_size() == ui::kLargestListCanvas);  // the star field of the stage lies around it
}

TEST_CASE("wide lists: a smaller size of the picture only with more entries than lines, and most of them filled (#454)",
          "[ui][wide][picture-size]") {
    const render::Size automatic{960, 540};
    const render::Size finer{1280, 720};
    const render::Size finest{1920, 1080};
    // `make(n)`: the list with n entries; `lines(canvas)`: how many it has room for.
    const auto check = [&](const auto& make, const auto& lines) {
        const std::size_t few = lines(automatic);
        REQUIRE(lines(finer) > few);
        REQUIRE(lines(finest) > lines(finer));
        CHECK_FALSE(make(few)->shows_more(finer, automatic));  // everything is in sight
        const std::size_t enough = (lines(finer) * 3 + 3) / 4;
        CHECK(make(std::max(few + 1, enough))->shows_more(finer, automatic));
        const std::size_t most = (lines(finest) * 3 + 3) / 4;
        if (most - 1 > few) {
            CHECK_FALSE(make(most - 1)->shows_more(finest, automatic));  // it would stand lost
        }
        CHECK(make(std::max(few + 1, most))->shows_more(finest, automatic));
        CHECK_FALSE(make(lines(finer))->shows_more(finest, finer));
        CHECK(make(lines(finest))->shows_more(finest, finer));
    };
    check(
        [](std::size_t n) {
            sim::ColoniesListView view = colonies();
            view.rows.resize(n, view.rows.front());
            return std::make_unique<ui::ColoniesListScreen>(std::move(view), colonies_art(), nullptr);
        },
        [](render::Size canvas) { return ui::ColoniesListLayout::for_canvas(canvas).rows(); });
    check(
        [](std::size_t n) {
            sim::PlanetsListView view = planets();
            view.planets.resize(n, view.planets.front());
            return std::make_unique<ui::PlanetsListScreen>(std::move(view), planets_art());
        },
        [](render::Size canvas) { return ui::PlanetsListLayout::for_canvas(canvas).rows(); });
}

TEST_CASE("wide lists: a restriction that shortens the planets list does not change its size (#454)",
          "[ui][wide][picture-size]") {
    sim::PlanetsListView view = planets();
    view.planets.resize(60, view.planets.front());
    ui::PlanetsListScreen list(std::move(view), planets_art());
    list.set_canvas({960, 540});
    const std::size_t before = list.state().list.order.size();
    REQUIRE(before == 60);
    REQUIRE(list.shows_more({1920, 1080}, {960, 540}));
    for (const ui::HelpArea& area : list.help().areas) {  // every button once
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            list.handle(mouse(type, {area.x1 + 2, area.y1 + 2}));
        }
        CHECK(list.shows_more({1920, 1080}, {960, 540}));
    }
}

namespace {

// Stands for the map: it shows more on every larger canvas.
class MapProbe final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "map-probe"; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return ui::kMapLargestCanvas; }
    [[nodiscard]] bool shows_more(render::Size /*canvas*/, render::Size /*than*/) const override { return true; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& surface) override { surface.fill(1); }
};

}  // namespace

TEST_CASE("wide lists: opened from a map at a smaller size a list keeps its place (#454)", "[ui][wide][picture-size]") {
    const render::Size automatic{960, 540};
    const render::Size finest{1920, 1080};
    const std::size_t lines = ui::ColoniesListLayout::for_canvas(automatic).rows();
    REQUIRE(lines < 20);
    REQUIRE(ui::ColoniesListLayout::for_canvas(finest).rows() > 20);
    const auto scroll = std::make_shared<ui::ColonyScroll>();
    ui::ScreenStack stack;
    ui::Surface surface;
    const auto map_size = [&] {
        stack.set_canvas(finest, {.now = true, .box_factor = 2, .other_canvases = true, .automatic = automatic});
    };
    const auto list_size = [&] { stack.set_canvas(automatic, {.other_canvases = true, .automatic = automatic}); };
    stack.push(std::make_unique<MapProbe>());
    map_size();
    const auto open = [&] {
        sim::ColoniesListView view = colonies();
        view.rows.resize(20, view.rows.front());
        auto made = std::make_unique<ui::ColoniesListScreen>(std::move(view), colonies_art(), nullptr);
        made->share_scroll(scroll);
        ui::ColoniesListScreen* list = made.get();
        stack.push(std::move(made));
        CHECK(list->canvas_width() == automatic.w);  // from the first moment on
        CHECK(list->canvas_height() == automatic.h);
        CHECK(stack.box_scale().factor == 1);
        CHECK(stack.picture_size() == automatic);
        list_size();
        stack.draw(surface);
        return list;
    };
    ui::ColoniesListScreen* list = open();
    ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, {100, 100});
    wheel.wheel = 20;  // to the top
    stack.handle(wheel);
    stack.draw(surface);
    REQUIRE(list->state().first == 0);
    for (int n = 0; n < 2; ++n) {
        ui::InputEvent close;
        close.key = ui::Key::escape;
        stack.handle(close);
        REQUIRE(stack.top()->name() == "map-probe");
        map_size();
        stack.draw(surface);
        CHECK(stack.picture_size() == finest);
        CHECK(open()->state().first == 0);
    }
}

TEST_CASE("wide lists: the note about a planet is as large as every other box (#454)", "[ui][wide][picture-size]") {
    auto art = std::make_shared<ui::ColoniesListArt>(*colonies_art());
    art->fonts = std::make_shared<render::FontSet>();
    auto strings = std::make_shared<formats::StringTable>();
    strings->strings.assign(800, "");
    art->texts.e = strings;
    const sim::ColoniesListView view = colonies();
    ui::ColoniesListState state;
    state.order.resize(view.rows.size());
    std::iota(state.order.begin(), state.order.end(), std::size_t{0});
    state.selected = view.rows.front().colony;
    const auto shown = [&](render::Size size, std::int32_t factor, bool note) {
        const ui::ColoniesListLayout layout = ui::ColoniesListLayout::for_canvas(size);
        const render::Framebuffer8 background = ui::make_colonies_picture(*art->background, layout);
        state.boxes = ui::BoxScale::over(size, factor);
        state.summary = note;
        ui::Surface surface;
        surface.set_size(size);
        ui::draw_colonies_list(surface, *art, view, state, nullptr, layout, &background);
        return surface;
    };
    const ui::Surface small = shown({960, 540}, 1, true);
    const ui::Surface small_bare = shown({960, 540}, 1, false);
    const ui::Surface large = shown({1920, 1080}, 2, true);
    int note = 0;
    int wrong = 0;
    for (std::int32_t y = 0; y < 1080; ++y) {
        for (std::int32_t x = 0; x < 1920; ++x) {
            const render::Point at{x / 2, y / 2};
            if (small.pixels().at(at) != small_bare.pixels().at(at)) {
                ++note;
                wrong += large.pixels().at({x, y}) == small.pixels().at(at) ? 0 : 1;
            }
        }
    }
    CHECK(note > 10000);
    CHECK(wrong == 0);
}
