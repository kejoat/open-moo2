// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page of a mod and the list of a game's scripts (#2804) without the player's data: where the parts stand, that a
// number is never cut, and that everything works with the keyboard alone. Letters are six pixels wide here, the small
// ones of a tight table five.
#include "openmoo2/ui/mod_page_screen.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "lost_press.hpp"
#include "openmoo2/ui/game_scripts_screen.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

constexpr std::int32_t kLetter = 6;
std::int32_t six_wide(const TextLook& look, std::string_view text) {
    return static_cast<std::int32_t>(text.size()) * (look.font == 1 ? kLetter - 1 : kLetter);
}
using Row = ModPageRow;
using Part = ModPagePart;

std::vector<Row> rows_of(std::vector<Part> parts, std::int32_t width = 600) {
    return mod_page_rows({.parts = std::move(parts)}, width, six_wide);
}
// The pixels a piece covers, from and to.
std::pair<std::int32_t, std::int32_t> span_of(const Row& row, const Row::Piece& p) {
    const std::int32_t w = six_wide({.font = row.small ? std::size_t{1} : std::size_t{2}}, p.text);
    return p.right ? std::pair{p.x - w, p.x} : std::pair{p.x, p.x + w};
}
// Nothing leaves the page, nothing touches its neighbour.
void check_apart(const std::vector<Row>& rows, std::int32_t width) {
    for (const Row& row : rows) {
        std::int32_t last = 0;
        bool first = true;
        for (const Row::Piece& piece : row.pieces) {
            if (piece.text.empty()) {
                continue;
            }
            const auto [from, to] = span_of(row, piece);
            INFO(piece.text << " from " << from << " to " << to);
            CHECK(from >= (first ? 0 : last + 6));
            CHECK(to <= width);
            last = to;
            first = false;
        }
        if (row.bar_width > 0) {
            CHECK(row.bar_x >= last + 6);
            CHECK(row.bar_x + row.bar_width <= width);
            CHECK(row.full <= row.bar_width);
        }
    }
}

InputEvent pressed(Key key, char character = 0) {
    InputEvent e;
    e.type = InputEvent::Type::key_down;
    e.key = key;
    e.character = character;
    return e;
}
using Kind = Transition::Kind;

}  // namespace

TEST_CASE("page of a mod: its window stands inside of every canvas", "[ui][mods][window]") {
    for (const render::Size canvas : {render::Size{640, 480}, {960, 720}, {1280, 540}, {853, 480}, {1720, 720}}) {
        INFO(canvas.w << "x" << canvas.h);
        const ModPageLayout l = mod_page_layout(canvas);
        const render::Rect panel = l.panel.rect(), field = l.panel.list();
        CHECK(panel.x >= 8);
        CHECK(panel.y >= 4);
        CHECK(panel.x + panel.w <= canvas.w - 8);
        CHECK(panel.y + panel.h <= canvas.h - 4);
        CHECK(std::abs(panel.x - (canvas.w - panel.x - panel.w)) <= 1);  // in the middle
        // What is read keeps the same distance on both sides, and the scroll bar stands between.
        CHECK(l.rows.x - field.x == 14);
        CHECK(l.bar.x - (l.rows.x + l.rows.w) == 14);
        CHECK(l.bar.x + l.bar.w < field.x + field.w);
        CHECK(l.whose.y > field.y);
        CHECK(l.rule_y > l.whose.y + kModPagePitch);
        CHECK(l.rows.y > l.rule_y + 3);
        CHECK(l.rows.y + l.rows.h <= field.y + field.h);
        CHECK(l.visible >= 20);
        for (const render::Rect& b : {l.scripts, l.close}) {
            CHECK(b.y >= field.y + field.h);
            CHECK(b.x >= panel.x + 8);
            CHECK(b.x + b.w <= panel.x + panel.w - 8);
            CHECK(b.y + b.h <= panel.y + panel.h);
        }
        // Eight columns of the longest numbers: none is cut.
        Part table{.kind = Part::Kind::table};
        std::vector<Part::Cell> cells;
        for (int c = 0; c < 8; ++c) {
            table.columns.push_back("A heading that is much too long");
            cells.push_back({.text = "-1000000000", .number = true});
        }
        table.rows.push_back(cells);
        const auto rows = rows_of({table}, l.rows.w);
        REQUIRE(rows.size() == 2);
        for (const Row::Piece& piece : rows[1].pieces) {
            CHECK(piece.text == "-1000000000");
        }
        check_apart(rows, l.rows.w);
        CHECK(rows[1].small == (8 * 11 * kLetter + 7 * 8 > l.rows.w));
        // Where even the small letters have no room, no number is shown in part.
        const auto tight = rows_of({table}, 200);
        check_apart(tight, 200);
        for (const Row::Piece& piece : tight[1].pieces) {
            CHECK(piece.text == "...");
        }
    }
}

TEST_CASE("page of a mod: a table stands in columns, numbers below each other", "[ui][mods][window]") {
    Part table{.kind = Part::Kind::table, .columns = {"Colony", "People", "Food"}};
    table.rows = {{{"Sol III", false}, {"8", true}, {"-12", true}},
                  {{"A name that is long", false}, {"12", true}, {"-", true}},
                  {{"Short", false}, {"", false}, {"", false}}};
    const auto rows = rows_of({table});
    REQUIRE(rows.size() == 4);
    check_apart(rows, 600);
    CHECK(rows[0].kind == Row::Kind::columns);
    for (std::size_t c = 1; c < 3; ++c) {  // the heading ends where its numbers end
        CHECK(rows[0].pieces[c].right);
        CHECK(rows[0].pieces[c].x == rows[1].pieces[c].x);
        CHECK(rows[1].pieces[c].x == rows[2].pieces[c].x);
        CHECK(rows[1].pieces[c].value);
    }
    CHECK_FALSE(rows[1].pieces[0].right);
    // Too narrow for all: the words give way, never a number.
    const auto narrow = rows_of({table}, 150);
    check_apart(narrow, 150);
    CHECK(narrow[2].pieces[0].text.ends_with("..."));
    CHECK(narrow[1].pieces[2].text == "-12");
}

TEST_CASE("page of a mod: bars begin below each other and are as full as their number", "[ui][mods][window]") {
    const auto bar = [](std::string text, std::optional<std::int64_t> value, std::int64_t most = 100) {
        return Part{.kind = Part::Kind::bar, .text = std::move(text), .value = value, .most = most};
    };
    const auto rows = rows_of({bar("Turn 1", 50), bar("Turn 10", 100), bar("Below", -25), bar("Nothing", 0),
                               bar("A little", 1, 1'000'000'000), bar("More than full", 1'000'000'000, 1),
                               bar("Not known", std::nullopt), bar("Least", -1'000'000'000, 1'000'000'000)});
    REQUIRE(rows.size() == 8);  // no gaps between them
    check_apart(rows, 600);
    const std::int32_t width = rows[0].bar_width;
    CHECK(width > 100);
    for (const Row& row : rows) {
        CHECK(row.bar_x == rows[0].bar_x);
    }
    // The last one is as far below 0 as the longest is above: the zero line of all of them is the middle.
    const std::int32_t right = width - rows[0].zero;
    CHECK(rows[0].zero == width / 2);
    CHECK(rows[0].full == right / 2);
    CHECK(rows[1].full == right);
    CHECK(rows[2].full == right / 4);
    CHECK(rows[2].below_zero);
    CHECK(rows[2].pieces[1].text == "-25");  // not by its colour alone
    CHECK(rows[3].full == 0);
    CHECK(rows[4].full == 1);
    CHECK(rows[5].full == right);
    CHECK(rows[6].bar_width == 0);
    CHECK(rows[6].pieces[1].text == "-");
    CHECK(rows[7].full == rows[7].zero);
    for (const Row& row : rows) {
        CHECK(row.zero == rows[0].zero);
        CHECK(row.full <= (row.below_zero ? row.zero : right));
    }
    // Without a number below 0 a bar has all the room; with a small one below 0 nearly all.
    CHECK(rows_of({bar("All", 100)})[0].zero == 0);
    CHECK(rows_of({bar("All", 100)})[0].full == width);
    const auto little = rows_of({bar("All", 100), bar("Little", -1)});
    CHECK(little[0].zero > 0);
    CHECK(little[0].zero < width / 20);
    CHECK(little[1].full >= 1);
}

TEST_CASE("page of a mod: words go on in the next line, whatever they are", "[ui][mods][window]") {
    const auto text = [](std::string words) { return Part{.kind = Part::Kind::text, .text = std::move(words)}; };
    const auto rows = rows_of({{.kind = Part::Kind::heading, .text = "Head"}, text("one two three four five")}, 60);
    REQUIRE(rows.size() == 5);
    CHECK(rows[0].kind == Row::Kind::heading);
    CHECK(rows[1].kind == Row::Kind::gap);
    CHECK(rows[2].pieces[0].text == "one two");
    CHECK(rows[3].pieces[0].text == "three four");
    for (const Row& row : rows_of({text(std::string(500, 'W'))}, 60)) {
        CHECK(six_wide({}, row.pieces[0].text) <= 60);
    }
    // A number goes to the next line with its unit, a sentence that only looks so does not.
    const auto money = rows_of({text("they take 25 BC, always")}, 14 * kLetter);
    REQUIRE(money.size() == 2);
    CHECK(money[0].pieces[0].text == "they take");
    CHECK(money[1].pieces[0].text == "25 BC, always");
    CHECK(rows_of({text("turn 25 is over")}, 8 * kLetter).at(0).pieces[0].text == "turn 25");
    // A width without room for a letter, a page without anything, letters of several bytes.
    CHECK_FALSE(rows_of({text("\xC3\xA4\xC3\xB6\xC3\xBC")}, 1).empty());
    CHECK(rows_of({}).empty());
    CHECK(rows_of({text(""), text("   ")}).size() <= 2);
    CHECK(mod_page_rows({.parts = {text("no")}, .instead = "a sentence"}, 600, six_wide).at(0).pieces[0].text ==
          "a sentence");
}

TEST_CASE("page of a mod: every key does what it says", "[ui][mods][window]") {
    int opened = 0;
    ModPageScreen page(nullptr, {.whose = "Mod \"A\""}, Language::english, [&opened] {
        ++opened;
        return Transition::stay();
    });
    CHECK_FALSE(page.opaque());
    for (const InputEvent& leaves : {pressed(Key::escape), pressed(Key::enter), pressed(Key::character, 'x')}) {
        CHECK(page.handle(leaves).kind == Kind::pop);
    }
    InputEvent held = pressed(Key::character, 'x');
    held.repeat = true;
    CHECK(page.handle(held).kind == Kind::stay);  // the key that opened it, still down
    CHECK(page.handle(pressed(Key::character, 'm')).kind == Kind::stay);
    CHECK(opened == 1);
    for (const Key key : {Key::up, Key::down, Key::page_up, Key::page_down, Key::home, Key::end, Key::space}) {
        CHECK(page.handle(pressed(key)).kind == Kind::stay);
    }
    // Opened from the list its button goes back there.
    ModPageScreen from_list(nullptr, {}, Language::german);
    CHECK(from_list.handle(pressed(Key::character, 'm')).kind == Kind::pop);
}

// F10 over the open page: its title and buttons follow, and the page is filled again (#2804).
TEST_CASE("page of a mod: an open page follows another language", "[ui][mods][window][language]") {
    struct Back {  // the other tests expect English
        ~Back() { set_access_look({}, Language::english); }
    } back;
    set_access_look({}, Language::english);
    int filled = 0;
    ModPageScreen page(nullptr, {.when = "Turn 2"}, Language::english);
    page.set_page_source([&filled] {
        ++filled;
        return ModPage{.when = "Spielzug 2"};
    });
    Surface surface;
    page.draw(surface);
    (void)page.handle(pressed(Key::down));
    CHECK(filled == 0);  // the script does not run for a look
    CHECK(page.page().when == "Turn 2");
    set_access_look({}, Language::german);
    page.draw(surface);  // also while the settings still lie over it
    CHECK(page.page().when == "Spielzug 2");
    page.draw(surface);
    (void)page.handle(pressed(Key::down));
    CHECK(filled == 1);
}

TEST_CASE("scripts of a game: the list by keyboard and mouse", "[ui][mods][window]") {
    std::vector<GameScriptRow> now{{.title = "A", .state = "runs", .page = true, .runs = true},
                                   {.title = "B", .state = "runs", .runs = true},
                                   {.title = "C", .state = "ended"}};
    std::vector<std::string> done;
    GameScriptsScreen::Actions actions;
    actions.rows = [&now] { return now; };
    actions.open = [&done](std::size_t i) {
        done.push_back(std::format("open {}", i));
        return Transition::stay();
    };
    actions.end = [&done](std::size_t i) {
        done.push_back(std::format("end {}", i));
        return Transition::stay();
    };
    GameScriptsScreen list(nullptr, Language::english, actions);
    CHECK_FALSE(list.enabled(GameScriptsButton::mods));  // nowhere to go
    (void)list.handle(pressed(Key::enter));
    (void)list.handle(pressed(Key::down));
    CHECK(list.chosen() == 1);
    CHECK_FALSE(list.enabled(GameScriptsButton::page));
    (void)list.handle(pressed(Key::enter));  // it has no page
    (void)list.handle(pressed(Key::character, 'e'));
    (void)list.handle(pressed(Key::down));
    (void)list.handle(pressed(Key::down));
    CHECK(list.chosen() == 2);
    (void)list.handle(pressed(Key::character, 'e'));  // ended already
    CHECK(done == std::vector<std::string>{"open 0", "end 1"});
    // What a question over the list has changed is there at the next look.
    now[2].runs = true;
    (void)list.tick();
    CHECK(list.enabled(GameScriptsButton::end));
    now.clear();
    (void)list.tick();
    CHECK_FALSE(list.enabled(GameScriptsButton::end));
    CHECK(list.handle(pressed(Key::enter)).kind == Kind::stay);
    CHECK(list.handle(pressed(Key::escape)).kind == Kind::pop);
    for (std::size_t b = 0; b < kGameScriptsButtons; ++b) {
        const render::Rect r = game_scripts_button_rect(static_cast<GameScriptsButton>(b));
        const render::Rect panel = kGameScriptsPanel.rect();
        CHECK(r.x > panel.x + 8);
        CHECK(r.x + r.w < panel.x + panel.w - 8);
        CHECK((b == 0 || r.x >= game_scripts_button_rect(static_cast<GameScriptsButton>(b - 1)).x + r.w + 4));
    }
}

TEST_CASE("lost press: page of a mod and the scripts of a game (#1507)", "[ui][mods][window][lost-press]") {
    int acts = 0;
    const auto act = [&acts](std::size_t /*script*/) {
        ++acts;
        return Transition::stay();
    };
    lost_press::check<ui::ModPageScreen>(
        [&] {
            return std::make_unique<ModPageScreen>(nullptr, ModPage{.whose = "Mod \"A\""}, Language::english,
                                                   [&act] { return act(0); });
        },
        {.acts = [&acts] { return acts; }});
    lost_press::check<ui::GameScriptsScreen>(
        [&] {
            return std::make_unique<GameScriptsScreen>(
                nullptr, Language::english,
                GameScriptsScreen::Actions{
                    .rows = [] { return std::vector<GameScriptRow>{{.title = "A", .page = true, .runs = true}}; },
                    .open = act,
                    .end = act,
                    .mods = [&act] { return act(0); }});
        },
        {.acts = [&acts] { return acts; }});
}

// The window is laid out anew at every step of a resize: how many letters are measured for it must not grow with the
// square of a word.
TEST_CASE("page of a mod: endless words are laid out quickly", "[ui][mods][window]") {
    std::size_t letters = 0;
    const LookWidth counted = [&letters](const TextLook& look, std::string_view text) {
        letters += text.size();
        return six_wide(look, text);
    };
    std::vector<Part> parts(20, {.kind = Part::Kind::heading, .text = std::string(1000, 'W')});
    parts.push_back({.kind = Part::Kind::bar, .text = std::string(1000, 'W'), .value = 1});
    parts.push_back({.kind = Part::Kind::table, .columns = {std::string(1000, 'W')}});
    const auto rows = mod_page_rows({.parts = parts}, 529, counted);
    CHECK(rows.size() > 20 * 11);
    CHECK(letters < 500'000);  // one letter dropped at a time: many millions
    // Nothing is lost or cut in the middle of a letter, and every line is as full as it can be.
    std::string umlauts;
    for (int i = 0; i < 300; ++i) {
        umlauts += "\xC3\xA4";
    }
    std::string again;
    const auto lines = rows_of({{.kind = Part::Kind::text, .text = umlauts}}, 101);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i].pieces[0].text;
        CHECK(line.size() % 2 == 0);
        CHECK(six_wide({}, line) <= 101);
        CHECK((i + 1 == lines.size() || six_wide({}, line) + 2 * kLetter > 101));
        again += line;
    }
    CHECK(again == umlauts);
}

// ---- the goals of a campaign (#2927) ----

TEST_CASE("page of the goals: how a goal stands comes behind its text or below it", "[ui][campaign][goals]") {
    const auto goal = [](std::string text, std::string state, bool pale = false) {
        return Part{.kind = Part::Kind::text, .text = std::move(text), .state = std::move(state), .pale = pale};
    };
    const auto near = rows_of({goal("hold it", "1 of 3")}, 20 * kLetter);
    REQUIRE(near.size() == 1);
    REQUIRE(near[0].pieces.size() == 2);
    CHECK(near[0].pieces[1].text == "1 of 3");
    CHECK(near[0].pieces[1].value);
    check_apart(near, 20 * kLetter);
    const auto below = rows_of({goal("hold all of them", "1 of 3", true)}, 20 * kLetter);
    REQUIRE(below.size() == 2);
    CHECK(below[1].pieces.at(0).text == "1 of 3");
    CHECK(below[1].pieces.at(0).pale);
    CHECK_FALSE(below[1].pieces.at(0).value);
    // A long one goes on in the next line and is never lost.
    const auto narrow = rows_of({goal("a", "no longer possible")}, 10 * kLetter);
    REQUIRE(narrow.size() == 3);
    CHECK(narrow[1].pieces.at(0).text == "no longer");
    check_apart(narrow, 10 * kLetter);
    // Lines that belong together have no empty one between them.
    CHECK(rows_of({goal("a", ""), {.kind = Part::Kind::text, .text = "b", .follows = true}}).size() == 2);
    CHECK(rows_of({goal("a", ""), goal("b", "")}).size() == 3);
}

TEST_CASE("page of the goals: a counter with a bar and one that is only a number", "[ui][campaign][goals]") {
    const auto rows = rows_of({{.kind = Part::Kind::bar, .text = "lamps", .value = 5, .most = 10},
                               {.kind = Part::Kind::bar, .text = "letters", .value = 3, .most = 10, .plain = true},
                               {.kind = Part::Kind::bar, .text = "trust", .value = -5, .most = 10}});
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].full > 0);
    CHECK(rows[1].bar_width == 0);
    CHECK(rows[1].zero == 0);
    CHECK(rows[1].pieces.at(1).text == "3");
    CHECK(rows[0].pieces.at(1).x == rows[1].pieces.at(1).x);  // the numbers stand below each other
    CHECK(rows[2].below_zero);
    check_apart(rows, 600);
}

// In the narrow strip the name of a counter is read before its bar is long; the bars of mods stay as they were.
TEST_CASE("page of the goals: the name of a counter has room before its bar", "[ui][campaign][goals]") {
    const auto row = [](bool named) {
        return rows_of(
                   {{.kind = Part::Kind::bar, .text = "burning lamps here", .value = 5, .most = 10, .named = named}},
                   190)
            .at(0);
    };
    CHECK(row(true).pieces.at(0).text == "burning lamps here");
    CHECK(row(true).bar_width >= 40);
    CHECK(row(false).pieces.at(0).text.ends_with("..."));
    const auto endless =
        rows_of({{.kind = Part::Kind::bar, .text = std::string(80, 'w'), .value = 5, .most = 10, .named = true}}, 190);
    CHECK(endless[0].pieces.at(0).text.ends_with("..."));
    CHECK(endless[0].bar_width >= 40);
    check_apart(endless, 190);
}

TEST_CASE("page of the goals: a counter that is only a number takes nothing from the bars", "[ui][campaign][goals]") {
    const Part bar{.kind = Part::Kind::bar, .text = "debt", .value = 200, .most = 200, .named = true};
    Part plain{.kind = Part::Kind::bar, .text = "luck", .value = -10, .most = 10, .plain = true, .named = true};
    const auto alone = rows_of({bar}, 190), both = rows_of({bar, plain}, 190);
    CHECK(both[0].zero == 0);  // below 0 without a bar: no zero line for the other one
    CHECK(both[0].full == both[0].bar_width);
    CHECK(both[0].bar_width >= 40);
    CHECK(both[1].bar_width == 0);
    CHECK(alone[0].zero == 0);
    // Numbers alone: nothing is kept for a bar, so a longer name fits.
    plain.text = "a rather long name of it";  // 144 of 190
    CHECK(rows_of({plain}, 190)[0].pieces.at(0).text == plain.text);
    CHECK(rows_of({plain, bar}, 190)[0].pieces.at(0).text.ends_with("..."));
}

TEST_CASE("page of the goals: O closes it, and what follows comes whichever way it closes", "[ui][campaign][goals]") {
    int followed = 0;
    const auto made = [&followed](bool then) {
        return ModPageScreen(nullptr, {.whose = "Dark Harbours"}, Language::english,
                             GoalsWindow{then ? std::function<Transition()>{[&followed] {
                                 ++followed;
                                 return Transition::stay();
                             }}
                                              : std::function<Transition()>{}});
    };
    ModPageScreen plain = made(false);
    CHECK(plain.name() == "campaign-goals");
    CHECK_FALSE(plain.opaque());
    REQUIRE(plain.held_buttons().size() >= 1);
    CHECK(plain.handle(pressed(Key::character, 'x')).kind == Kind::stay);  // the key of the mods' pages
    CHECK(plain.handle(pressed(Key::character, 'm')).kind == Kind::stay);
    CHECK(plain.handle(pressed(Key::character, 'o')).kind == Kind::pop);
    ModPageScreen page = made(true);
    int expected = 0;
    for (const InputEvent& leaves : {pressed(Key::escape), pressed(Key::enter), pressed(Key::character, 'o')}) {
        CHECK(page.handle(leaves).kind == Kind::pop);
        CHECK(followed == ++expected);
    }
    InputEvent right;
    right.type = InputEvent::Type::mouse_down;
    right.button = MouseButton::right;
    right.pos = {300, 200};
    CHECK(page.handle(right).kind == Kind::pop);
    CHECK(followed == ++expected);
    InputEvent held = pressed(Key::character, 'o');
    held.repeat = true;
    CHECK(page.handle(held).kind == Kind::stay);
}
