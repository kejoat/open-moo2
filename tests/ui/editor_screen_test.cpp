// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pages of the campaign editor's guide (#1638) without game data: every page with the keys alone and with the mouse
// alone, typing, goals, undo, leaving. The pictures and the room of the words: editor_screen_data_test.cpp.
#include "openmoo2/ui/editor_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../../src/ui/src/editor_places.hpp"
#include "../editor/made_up_galaxy.hpp"
#include "../editor/text_bench.hpp"
#include "../test_tmp.hpp"
#include "editor_desk.hpp"
#include "field_stack.hpp"
#include "lost_press.hpp"
#include "openmoo2/campaign/package.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using namespace openmoo2::ui;
using namespace openmoo2::ui::editor_spot;
using editor::Card;
using editor::FieldKind;

TEST_CASE("editor: the shortest way is Enter and NEXT, without touching anything", "[ui][editor]") {
    for (const Language language : {Language::english, Language::german}) {
        Desk d(language);
        CHECK(d.screen->page() == EditorPage::name);
        CHECK(d.screen->takes_text());
        d.fields.key(Key::enter);  // in the field of the name
        for (const EditorPage page : {EditorPage::who, EditorPage::galaxy, EditorPage::tasks, EditorPage::words}) {
            CHECK(d.screen->page() == page);
            CHECK_FALSE(d.screen->status().empty());
            if (page != EditorPage::words) {
                d.press(kNext);
            }
        }
        d.press(kPlay);
        CHECK(d.played == 1);
        CHECK(d.can_be_played());
        CHECK(d.desk->work->undo_name().empty());
        CHECK(d.desk->work->lamp() == editor::Work::Lamp::untouched);
    }
}

TEST_CASE("editor: Tab reaches every spot of every page once and comes back", "[ui][editor]") {
    Desk d;
    for (const EditorPage page :
         {EditorPage::name, EditorPage::who, EditorPage::galaxy, EditorPage::tasks, EditorPage::words}) {
        REQUIRE(d.screen->page() == page);
        const int first = d.screen->focus();
        // The spots are asked for anew after each step: going to a field of a goal opens its buttons.
        std::set<int> seen;
        int steps = 0;
        do {
            seen.insert(d.screen->focus());
            d.fields.key(Key::tab);
            ++steps;
        } while (d.screen->focus() != first && steps < 200);
        INFO("page " << static_cast<int>(page));
        CHECK(steps < 200);
        for (const EditorScreen::Spot& s : d.screen->spots()) {
            INFO("spot " << s.id);
            CHECK(seen.contains(s.id) == s.enabled);
        }
        // And the other way round.
        d.fields.key(Key::tab, true);
        CHECK(d.screen->focus() != first);
        d.fields.key(Key::tab);
        CHECK(d.screen->focus() == first);
        if (page != EditorPage::words) {
            d.press(kNext);
        }
    }
    for (int n = 0; n < 4; ++n) {
        d.fields.key(Key::escape);
    }
    CHECK(d.screen->page() == EditorPage::name);
    CHECK(d.left == 0);
    d.fields.key(Key::escape);
    CHECK(d.left == 1);
}

TEST_CASE("editor: no two spots of a page lie on each other", "[ui][editor]") {
    Desk d;
    editor::Plan full = d.plan();
    full.rivals.push_back({.id = "b", .race = 1});
    for (std::size_t c = 1; c < editor::kMostTasks; ++c) {
        full.tasks.push_back(*editor::new_task(static_cast<Card>(c), full, d.desk->work->galaxy(), false));
    }
    REQUIRE(d.desk->work->change("full", full).empty());
    for (int page = 0; page < static_cast<int>(kEditorPages); ++page) {
        const auto all = d.screen->spots();
        for (std::size_t i = 0; i < all.size(); ++i) {
            const render::Rect a = all[i].rect;
            const render::Rect panel = kEditorPanel.rect();
            INFO("page " << page << " spot " << all[i].id);
            CHECK(
                (a.x >= panel.x && a.y >= panel.y && a.x + a.w <= panel.x + panel.w && a.y + a.h <= panel.y + panel.h));
            for (std::size_t k = i + 1; k < all.size(); ++k) {
                const render::Rect b = all[k].rect;
                INFO("and " << all[k].id);
                CHECK((a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y));
            }
        }
        if (page < 4) {
            d.press(kNext);
        }
    }
}

TEST_CASE("editor: the name is typed with any sign, and the marked one goes with the first letter", "[ui][editor]") {
    Desk d;
    d.fields.type("Who stole the sun?");
    CHECK(d.plan().title == "Who stole the sun?");
    CHECK(d.desk->work->document().steps() == 1);
    d.fields.ctrl('z');
    CHECK(d.plan().title == "My campaign");
    d.fields.ctrl('y');
    CHECK(d.plan().title == "Who stole the sun?");
    // Nothing left: the line at the bottom says so and names it again.
    d.fields.ctrl('a');
    d.fields.key(Key::backspace);
    CHECK(d.desk->work->checking());
    d.desk->work->tick(300);
    CHECK_FALSE(d.spot(kPlay).enabled);
    d.press(kRepair);
    CHECK(d.plan().title == "My campaign");
    CHECK(d.spot(kPlay).enabled);
}

TEST_CASE("editor: a place at the home of a removed opponent is said to be an ordinary star now", "[ui][editor]") {
    Desk d;
    d.click(kNext);
    REQUIRE(d.screen->page() == EditorPage::who);
    d.press(kSeat + 2);
    REQUIRE(d.plan().rivals.size() == 2);
    editor::Plan to = d.plan();
    to.places.push_back({.id = "yard", .star = editor::home_of(d.desk->work->galaxy(), 2)});
    REQUIRE(d.desk->work->change("yard", to).empty());
    d.press(kRemoveRival);
    REQUIRE(d.plan().rivals.size() == 1);
    CHECK(d.screen->status().find("ordinary star") != std::string::npos);
}

TEST_CASE("editor: a place of an event that moves with the opponents is said", "[ui][editor]") {
    Desk d;
    d.click(kNext);
    REQUIRE(d.screen->page() == EditorPage::who);
    editor::Plan to = d.plan();
    to.places.push_back({.id = "yard", .star = 14});  // the second opponent of the made-up galaxy lives there
    REQUIRE(d.desk->work->change("yard", to).empty());
    d.press(kSeat + 2);
    REQUIRE(d.plan().rivals.size() == 2);
    CHECK(d.screen->status().find("another star") != std::string::npos);
}

TEST_CASE("editor: who plays, with the mouse and with the keys", "[ui][editor]") {
    Desk d;
    d.click(kNext);
    REQUIRE(d.screen->page() == EditorPage::who);
    CHECK_FALSE(d.spot(kRace + d.plan().race).enabled);  // the player has it, and the first opponent is chosen
    d.click(kRace + 3);
    CHECK(d.plan().rivals.front().race == 3);
    d.click(kStrength + 2);
    CHECK(d.plan().rivals.front().strength == editor::Strength::strong);
    CHECK_FALSE(d.spot(kRemoveRival).enabled);  // one there must be
    d.press(kSeat + 2);
    REQUIRE(d.plan().rivals.size() == 2);
    CHECK(d.desk->place.seat == 2);
    d.press(kSeat + 3);
    CHECK(d.plan().rivals.size() == 3);
    d.press(kRemoveRival);
    CHECK(d.plan().rivals.size() == 2);
    d.press(kSeat);
    CHECK_FALSE(d.has(kStrength));  // the player has no strength
    d.press(kRace + 9);
    CHECK(d.plan().race == 9);
    CHECK(d.can_be_played());
    while (!d.desk->work->undo_name().empty()) {
        d.fields.ctrl('z');
    }
    CHECK(d.plan().rivals.size() == 1);
}

TEST_CASE("editor: another galaxy, and the one before", "[ui][editor]") {
    Desk d;
    d.click(kNext);
    d.click(kNext);
    REQUIRE(d.screen->page() == EditorPage::galaxy);
    const std::uint32_t first = d.plan().seed;
    CHECK_FALSE(d.spot(kGalaxyBefore).enabled);
    d.fields.key(Key::enter);  // the keys begin at NEW GALAXY
    d.fields.key(Key::enter);
    CHECK(d.plan().seed == 1001);
    d.click(kGalaxyBefore);
    d.click(kGalaxyBefore);
    CHECK(d.plan().seed == first);
    d.click(kSize + 2);
    CHECK(d.plan().size == 2);
    CHECK(d.can_be_played());
}

TEST_CASE("editor: goals are cards and sentences with fields", "[ui][editor]") {
    Desk d;
    for (int n = 0; n < 3; ++n) {
        d.click(kNext);
    }
    REQUIRE(d.screen->page() == EditorPage::tasks);
    // The number of the first goal: digits write it, arrows and the buttons change it.
    const auto field = [&](int task, FieldKind kind) {
        const auto pieces = editor::sentence_of(d.plan().tasks[static_cast<std::size_t>(task)], d.plan(), {"1"}, false);
        int n = 0;
        for (const editor::Piece& p : pieces) {
            if (p.field == kind) {
                break;
            }
            n += p.field != FieldKind::none ? 1 : 0;
        }
        return kFieldOfTask + 10 * task + n;
    };
    d.tab_to(field(0, FieldKind::count));
    d.fields.type("4");
    CHECK(d.plan().tasks[0].count == 4);
    d.fields.key(Key::right);
    CHECK(d.plan().tasks[0].count == 5);
    d.fields.key(Key::left);
    d.fields.key(Key::left);
    CHECK(d.plan().tasks[0].count == 3);
    d.click(kMore);
    CHECK(d.plan().tasks[0].count == 4);
    d.tab_to(field(0, FieldKind::until));
    d.fields.type("120");
    CHECK(d.plan().tasks[0].until == 120);
    d.tab_to(field(0, FieldKind::must));
    d.fields.key(Key::enter);
    CHECK_FALSE(d.plan().tasks[0].must);
    CHECK_FALSE(d.spot(kPlay).enabled);  // nobody can win it now
    d.fields.key(Key::enter);
    CHECK(d.plan().tasks[0].must);

    // A place: the card opens it, a click takes a star, the name is typed there and counted.
    d.click(kCard + 1);
    REQUIRE(d.plan().tasks.size() == 2);
    const int star = d.plan().tasks[1].star;
    CHECK(d.has(kStarName));
    const editor::GalaxyFacts& galaxy = d.desk->work->galaxy();
    int other = -1;
    for (int s = 0; s < static_cast<int>(galaxy.stars.size()); ++s) {
        const editor::StarFact& f = galaxy.stars[static_cast<std::size_t>(s)];
        other = s != star && f.can_be_settled() && f.home < 0 ? s : other;
    }
    const render::Rect map = d.spot(kMap).rect;
    d.fields.click(star_map_at(galaxy, map, other));
    CHECK(d.plan().tasks[1].star == other);
    d.fields.click(star_map_at(galaxy, map, editor::home_of(galaxy, 1)));  // somebody lives there
    CHECK(d.plan().tasks[1].star == other);
    d.tab_to(kStarName);
    d.fields.type("The last lighthouse");
    CHECK(d.plan().tasks[1].name == "The last light");  // fourteen letters
    d.fields.key(Key::enter);
    CHECK(d.screen->focus() != kStarName);
    // The same with the keys: arrows walk over the stars, Enter takes one.
    d.tab_to(kMap);
    d.fields.key(Key::left);
    d.fields.key(Key::up);
    d.fields.key(Key::enter);
    CHECK(d.can_be_played() == (d.desk->work->advice().kind != editor::Advice::Kind::stop));

    // As many goals as have room, and away with one.
    for (const int card : {2, 3, 5}) {
        d.press(kCard + card);
    }
    CHECK(d.plan().tasks.size() == editor::kMostTasks);
    CHECK_FALSE(d.spot(kCard).enabled);
    d.tab_to(field(4, FieldKind::count));
    d.fields.key(Key::del);
    CHECK(d.plan().tasks.size() == 4);
    CHECK(d.plan().tasks.back().card == Card::ally);
    d.click(kUndo);
    CHECK(d.plan().tasks.size() == 5);
}

TEST_CASE("editor: the words begin with the program's own and are typed in the box", "[ui][editor]") {
    Desk d;
    for (int n = 0; n < 4; ++n) {
        d.click(kNext);
    }
    REQUIRE(d.screen->page() == EditorPage::words);
    CHECK(d.screen->takes_text());
    const std::string own = d.plan().begin;
    d.fields.ctrl('a');
    d.fields.type("One");
    d.fields.key(Key::enter);
    d.fields.type("Two");
    CHECK(d.plan().begin == "One\nTwo");
    d.fields.key(Key::up);
    d.fields.key(Key::home);
    d.fields.type("x");
    CHECK(d.plan().begin == "xOne\nTwo");
    d.click(kShow);
    CHECK(d.shown == 1);
    d.click(kWhich + 1);
    d.click(kArea);
    d.fields.ctrl('a');
    d.fields.type("Done!");
    CHECK(d.plan().end == "Done!");
    CHECK(d.plan().begin == "xOne\nTwo");
    // Emptied and left: the program's words come back.
    d.press(kWhich);
    d.tab_to(kArea);
    d.fields.ctrl('a');
    d.fields.key(Key::backspace);
    CHECK(d.plan().begin.empty());
    d.fields.key(Key::tab);
    CHECK(d.plan().begin == own);
    CHECK(d.can_be_played());
    d.click(kNext);  // DONE
    CHECK(d.left == 1);
}

TEST_CASE("editor: the desk keeps the page and the letter through a test", "[ui][editor]") {
    Desk d;
    for (int n = 0; n < 4; ++n) {
        d.click(kNext);
    }
    d.fields.ctrl('a');
    d.fields.type("abc");
    d.fields.key(Key::left);
    // The screen is made anew, as after a test.
    EditorScreen again(nullptr, nullptr, d.desk, Language::english, {});
    CHECK(again.page() == EditorPage::words);
    CHECK(again.takes_text());
    InputEvent letter;
    letter.key = Key::character;
    letter.character = 'x';
    (void)again.handle(letter);
    CHECK(d.plan().begin == "abxc");
}

TEST_CASE("editor: a right click explains, beside everything it goes back", "[ui][editor]") {
    Desk d;
    d.click(kNext);
    InputEvent e;
    e.type = InputEvent::Type::mouse_down;
    e.button = MouseButton::right;
    e.pos = {kEditorPanel.at.x + 3, kEditorPanel.at.y + 3};
    d.fields.stack.handle(e);
    CHECK(d.screen->page() == EditorPage::name);
}

TEST_CASE("editor: leaving waits for the saving, and a second time leaves all the same", "[ui][editor]") {
    Desk d;  // with a folder that cannot be made
    d.desk->work = [] {
        auto work = editor::Work::begin("en", std::filesystem::path{std::string(4000, 'x')}, 1, test::made_up_look());
        REQUIRE(work.has_value());
        return std::move(*work);
    }();
    d.fields.type("Mine");
    d.fields.key(Key::escape);
    CHECK(d.left == 0);
    CHECK(d.screen->status().starts_with("Not saved"));
    d.fields.key(Key::escape);
    CHECK(d.left == 1);
}

TEST_CASE("editor: DONE waits until it was said why a text was taken back (#2794)", "[ui][editor][limits]") {
    test::Bench b;
    b.fill(test::kEn, 40, {test::words(test::kEn, b.key(b.begin()), "X")});
    Desk d;
    d.desk->work = std::move(b.work);
    for (int n = 0; n < 4; ++n) {
        d.press(kNext);
    }
    REQUIRE(d.screen->page() == EditorPage::words);
    REQUIRE(d.desk->work->type(editor::Work::Text::begin, "t", "").empty());
    d.click(kNext);  // at once: with Tab the field is left before, and the page has said it
    CHECK(d.left == 0);
    CHECK(d.screen->status().starts_with("The text says again what it said before"));
    d.click(kNext);
    CHECK(d.left == 1);
    CHECK(d.desk->work->plan().begin == "X");
}

TEST_CASE("editor: light shows where the keys are, after Tab as well as after an arrow (#1420)", "[ui][editor][mark]") {
    // What the stack lights up: the place the window names, while the player goes by keys.
    const auto lit = [](const Desk& d) {
        return d.fields.stack.by_keys() ? d.screen->mark_fields().chosen : std::nullopt;
    };
    Desk d;
    CHECK(d.screen->takes_text());
    CHECK_FALSE(lit(d));  // in a text the cursor shows it
    d.fields.key(Key::tab);
    REQUIRE_FALSE(d.screen->takes_text());
    CHECK(lit(d) == d.spot(d.screen->focus()).rect);
    CHECK(d.screen->mark_fields().places.empty());  // the arrows stay the window's own
    d.fields.mouse(InputEvent::Type::mouse_move, {5, 5});
    CHECK_FALSE(lit(d));  // the mouse takes it away
    Desk by_arrow;
    by_arrow.fields.key(Key::down);
    REQUIRE_FALSE(by_arrow.screen->takes_text());
    CHECK(lit(by_arrow) == by_arrow.spot(by_arrow.screen->focus()).rect);
}

TEST_CASE("editor: another galaxy comes as fast as the keys, NEXT and PLAY IT wait (#1420)", "[ui][editor][mark]") {
    Desk d;
    d.tab_to(kNext);
    CHECK_FALSE(d.screen->stepped_line().has_value());
    d.tab_to(kPlay);
    CHECK_FALSE(d.screen->stepped_line().has_value());
    d.press(kNext);
    d.press(kNext);
    REQUIRE(d.screen->page() == EditorPage::galaxy);
    d.press(kNewGalaxy);
    const std::uint32_t before = d.seed;
    InputEvent again;  // at once, without the time in which a window rests
    again.key = Key::enter;
    d.fields.stack.handle(again);
    CHECK(d.seed == before + 1);
}

TEST_CASE("editor: the counter of the lines on the last page of the guide lies under no button (#2572)",
          "[ui][editor]") {
    Desk d;
    while (d.screen->page() != EditorPage::words) {
        d.press(kNext);
    }
    const render::Rect count = editor_places::kWordsCount;
    for (const EditorScreen::Spot& s : d.screen->spots()) {
        INFO("spot " << s.id);
        CHECK((s.rect.x + s.rect.w <= count.x || count.x + count.w <= s.rect.x || s.rect.y + s.rect.h <= count.y ||
               count.y + count.h <= s.rect.y));
    }
}

TEST_CASE("editor: SHOW ME opens the page of the peoples at the one that is meant", "[ui][editor][review]") {
    Desk d;
    editor::Plan two = d.plan();
    two.rivals.push_back({.id = "rival_2", .race = 3});
    REQUIRE(d.desk->work->change("two", two).empty());
    for (const std::size_t seat : {std::size_t{0}, std::size_t{1}, std::size_t{2}}) {
        INFO("seat " << seat);
        d.desk->place = {.page = EditorPage::who};
        d.desk->place.aim =
            editor::Target{.where = editor::Target::Where::who, .station = d.plan().map, .number = seat};
        const EditorScreen page(nullptr, nullptr, d.desk, Language::english, {});
        CHECK(page.focus() == kSeat + static_cast<int>(seat));
        CHECK(d.desk->place.seat == seat);
    }
}

TEST_CASE("editor: a button held when the window loses the focus is forgotten (#1507)", "[ui][editor][lost-press]") {
    Desk d;
    d.press(kNext);  // the page with buttons, lamps and lists
    lost_press::More more;
    more.grid = false;
    int acts = 0;
    more.acts = [&acts] { return acts; };
    more.shows = [](const Screen& screen) {
        const auto& editor = dynamic_cast<const EditorScreen&>(screen);
        return std::format("{} {}", static_cast<int>(editor.page()), editor.focus());
    };
    for (const EditorScreen::Spot& s : d.screen->spots()) {
        more.points.push_back({s.rect.x + s.rect.w / 2, s.rect.y + s.rect.h / 2});
    }
    lost_press::check<EditorScreen>(
        [&] {
            EditorScreen::Host host;
            host.play = host.leave = [&acts] {
                ++acts;
                return Transition::stay();
            };
            return std::make_unique<EditorScreen>(nullptr, nullptr, d.desk, Language::english, std::move(host));
        },
        more);
}
