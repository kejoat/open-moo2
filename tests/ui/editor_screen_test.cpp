// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pages of the campaign editor's guide (#1638) without game data: every page with the keys alone and with the mouse
// alone, typing, goals, undo, leaving. The pictures and the room of the words: editor_screen_data_test.cpp.
#include "openmoo2/ui/editor_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../editor/made_up_galaxy.hpp"
#include "../test_tmp.hpp"
#include "field_stack.hpp"
#include "openmoo2/campaign/package.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;
using namespace openmoo2::ui::editor_spot;
using editor::Card;
using editor::FieldKind;

namespace {

struct Desk {
    test::FieldStack fields{false};
    std::shared_ptr<EditorDesk> desk = std::make_shared<EditorDesk>();
    EditorScreen* screen = nullptr;
    int played = 0, left = 0, shown = 0;
    std::uint32_t seed = 1000;

    explicit Desk(Language language = Language::english) {
        auto work = editor::Work::begin(language == Language::german ? "de" : "en", test::unique_root("editor-desk"),
                                        100, test::made_up_look());
        REQUIRE(work.has_value());
        desk->work = std::move(*work);
        fields.stack.push(std::make_unique<test::Above>());  // the list below
        EditorScreen::Host host;
        host.play = [this] {
            ++played;
            return Transition::stay();
        };
        host.leave = [this] {
            ++left;
            return Transition::pop();
        };
        host.show_box = [this](const std::string&, const std::string&) {
            ++shown;
            return Transition::stay();
        };
        host.new_seed = [this] { return seed++; };
        screen = &fields.open<EditorScreen>(nullptr, nullptr, desk, language, std::move(host));
    }
    [[nodiscard]] const editor::Plan& plan() const { return desk->work->plan(); }
    [[nodiscard]] EditorScreen::Spot spot(int id) const {
        const auto all = screen->spots();
        const auto at = std::ranges::find(all, id, &EditorScreen::Spot::id);
        INFO("spot " << id);
        REQUIRE(at != all.end());
        return *at;
    }
    [[nodiscard]] bool has(int id) const {
        const auto all = screen->spots();
        return std::ranges::find(all, id, &EditorScreen::Spot::id) != all.end();
    }
    void click(int id) {
        const render::Rect r = spot(id).rect;
        fields.click({r.x + r.w / 2, r.y + r.h / 2});
    }
    // With Tab to a spot, as somebody without a mouse goes.
    void tab_to(int id) {
        for (int n = 0; n < 100 && screen->focus() != id; ++n) {
            fields.key(Key::tab);
        }
        INFO("spot " << id);
        REQUIRE(screen->focus() == id);
    }
    void press(int id) {
        tab_to(id);
        fields.key(Key::enter);
    }
    [[nodiscard]] bool can_be_played() const {
        return campaign::open_package(desk->work->document().files()).has_value();
    }
};

}  // namespace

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
    CHECK_FALSE(d.spot(kPlay).enabled);
    d.press(kRepair);
    CHECK(d.plan().title == "My campaign");
    CHECK(d.spot(kPlay).enabled);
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
