// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page "goals and events" of the campaign editor (#2100), without game data: every part has its place on a canvas
// of every width, a map is built with the mouse alone and with the keys alone, marks are pulled along the time line,
// and nothing that is typed or held gets lost. Pictures and the room of the words: editor_rules_data_test.cpp.
#include "openmoo2/ui/editor_rules.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "editor_desk.hpp"
#include "lost_press.hpp"
#include "openmoo2/editor/rule_edit.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/editor_check.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using namespace openmoo2::ui::rules_spot;
using editor::Rule;
using editor::RuleKind;
using editor::RuleRef;
using Tab = RulesPlace::Tab;

namespace {

constexpr std::array<render::Size, 12> kCanvases{{{640, 480},
                                                  {640, 600},
                                                  {854, 480},
                                                  {958, 540},
                                                  {960, 540},
                                                  {1024, 768},
                                                  {1280, 720},
                                                  {1598, 900},
                                                  {1600, 900},
                                                  {1920, 540},
                                                  {2560, 720},
                                                  {3840, 1080}}};

struct LargeBoxes {
    explicit LargeBoxes(bool on) {
        AccessSettings access;
        access.large_boxes = on;
        set_access_look(access);
    }
    ~LargeBoxes() { set_access_look({}); }
    LargeBoxes(const LargeBoxes&) = delete;
    LargeBoxes& operator=(const LargeBoxes&) = delete;
    LargeBoxes(LargeBoxes&&) = delete;
    LargeBoxes& operator=(LargeBoxes&&) = delete;
};

// The desk with the page open, from the fourth page of the guide.
struct RulesDesk : Desk {
    MapRulesScreen* page = nullptr;
    explicit RulesDesk(render::Size canvas = {1280, 720}, Language language = Language::english) : Desk(language) {
        fields.stack.set_canvas(canvas, {.now = true});
        while (screen->page() != EditorPage::tasks) {
            press(kNext);
        }
        press(kRulesPage);
        top();
    }
    void top() {
        page = dynamic_cast<MapRulesScreen*>(fields.stack.top());
        REQUIRE(page != nullptr);
        screen = nullptr;
    }
    [[nodiscard]] MapRulesScreen::Spot at(int id) const {
        const auto all = page->spots();
        const auto spot = std::ranges::find(all, id, &MapRulesScreen::Spot::id);
        INFO("spot " << id);
        REQUIRE(spot != all.end());
        return *spot;
    }
    [[nodiscard]] bool shows(int id) const {
        const auto all = page->spots();
        return std::ranges::find(all, id, &MapRulesScreen::Spot::id) != all.end();
    }
    void hit(int id) {
        const render::Rect r = at(id).rect;
        fields.click({r.x + r.w / 2, r.y + r.h / 2});
    }
    // The spot with this label among the fields of the sentences.
    [[nodiscard]] int field(std::string_view label) const {
        for (const auto& s : page->spots()) {
            if (s.id >= kRuleField && s.label == label) {
                return s.id;
            }
        }
        INFO("field " << label);
        REQUIRE(false);
        return 0;
    }
    // A row of the open list by its words, with the wheel as far as it must be.
    void take(std::string_view words) {
        const auto& all = page->rows();
        const auto row = std::ranges::find(all, words, &MapRulesScreen::Row::text);
        INFO("row " << words);
        REQUIRE(row != all.end());
        const auto n = static_cast<std::size_t>(row - all.begin());
        const render::Rect list = at(page->where().open == RulesPlace::Open::none ? kList : kPick).rect;
        for (int k = 0; k < 200 && !page->row_rect(n); ++k) {
            InputEvent wheel;
            wheel.type = InputEvent::Type::mouse_wheel;
            wheel.pos = {list.x + 20, list.y + 5};
            wheel.wheel = k < 100 ? 1 : -1;
            fields.stack.handle(wheel);
        }
        REQUIRE(page->row_rect(n).has_value());
        const render::Rect r = *page->row_rect(n);
        fields.click({r.x + 40, r.y + r.h / 2});
    }
    // The same with the keys: letters, then down to it.
    void key_take(std::string_view words) {
        REQUIRE(page->focus() == kPick);
        for (int n = 0; n < 200; ++n) {
            const auto& all = page->rows();
            if (all[page->where().row].text == words) {
                fields.key(Key::enter);
                return;
            }
            fields.key(Key::down);
        }
        INFO("row " << words);
        REQUIRE(false);
    }
    void to(int id) {
        for (int n = 0; n < 200 && page->focus() != id; ++n) {
            fields.key(Key::tab);
        }
        INFO("spot " << id);
        REQUIRE(page->focus() == id);
    }
    void enter(int id) {
        to(id);
        fields.key(Key::enter);
    }
    [[nodiscard]] const std::vector<Rule>& rules() const { return page->rules(); }
    [[nodiscard]] std::string short_of(std::size_t n) const { return rules().at(n).short_words; }
    void narrow_to(int tab) {
        if (shows(kRulesTab + tab)) {
            hit(kRulesTab + tab);
        }
    }
    void mouse(InputEvent::Type type, render::Point p) {
        InputEvent e;
        e.type = type;
        e.pos = p;
        e.button = MouseButton::left;
        e.clicks = 1;
        fields.stack.handle(e);
    }
};

bool apart(const render::Rect& a, const render::Rect& b) {
    return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}
render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}
void playable(const RulesDesk& d) {
    CHECK(d.can_be_played());
}

// Every part lies inside the canvas and no two lie on each other.
void check_places(const RulesDesk& d, render::Size canvas) {
    const auto all = d.page->spots();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const render::Rect a = all[i].rect;
        INFO("canvas " << canvas.w << " x " << canvas.h << ", spot " << all[i].id << " \"" << all[i].label << "\" at "
                       << a.x << ", " << a.y << ", " << a.w << " x " << a.h);
        CHECK((a.w > 0 && a.h > 0 && a.x >= 0 && a.y >= 0 && a.x + a.w <= canvas.w && a.y + a.h <= canvas.h));
        for (std::size_t k = i + 1; k < all.size(); ++k) {
            INFO("and " << all[k].id << " \"" << all[k].label << "\"");
            CHECK(apart(a, all[k].rect));
        }
    }
}

}  // namespace

TEST_CASE("editor, goals and events: every part has its place on every canvas", "[ui][editor][rules]") {
    for (const bool large : {false, true}) {
        const LargeBoxes boxes(large);
        for (const render::Size canvas : kCanvases) {
            for (const Language language : {Language::english, Language::german}) {
                RulesDesk d(canvas, language);
                CHECK(d.fields.stack.picture_size() == canvas);
                auto& work = *d.desk->work;
                for (std::size_t c = 0; c < editor::kEventCards; ++c) {
                    REQUIRE(work.change_rules("e", "map",
                                              [&](const editor::RuleEdit& e) {
                                                  return e.add_event(static_cast<editor::EventCard>(c));
                                              })
                                .fault.en.empty());
                }
                for (const bool extended : {false, true}) {
                    if (extended) {
                        d.hit(kExtended);
                    }
                    for (const int tab : {0, 1, 2}) {
                        d.narrow_to(tab);
                        check_places(d, canvas);
                    }
                    d.narrow_to(1);
                    d.hit(kAddRule);
                    check_places(d, canvas);
                    d.fields.key(Key::escape);
                    // Each field of the longest one opened once: its answer has a place.
                    const auto count = d.rules().size();
                    for (std::size_t r = 0; r < count; ++r) {
                        d.narrow_to(1);
                        d.take(d.short_of(r));
                        d.narrow_to(2);
                        std::vector<int> all;
                        for (const auto& s : d.page->spots()) {
                            if (s.id >= kRuleField) {
                                all.push_back(s.id);
                            }
                        }
                        for (const int id : all) {
                            d.narrow_to(2);
                            if (d.shows(id)) {
                                d.hit(id);
                            }
                            check_places(d, canvas);
                            if (d.page->where().open != RulesPlace::Open::none) {
                                d.fields.key(Key::escape);
                            }
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("editor, goals and events: Tab reaches everything once and comes back", "[ui][editor][rules]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1920, 540}}) {
        RulesDesk d(canvas);
        d.hit(kExtended);
        d.page->own_size_room(true, false, 0);
        REQUIRE(d.desk->work
                    ->change_rules("e", "map",
                                   [](const editor::RuleEdit& e) { return e.add_event(editor::EventCard::attack); })
                    .fault.en.empty());
        for (int tab = 0; tab < 3; ++tab) {
            d.narrow_to(1);
            d.take(d.short_of(1));
            d.narrow_to(tab);
            const int first = d.page->focus();
            std::set<int> reached;
            int steps = 0;
            do {
                reached.insert(d.page->focus());
                d.fields.key(Key::tab);
                ++steps;
            } while (d.page->focus() != first && steps < 200);
            INFO("canvas " << canvas.w << ", tab " << tab);
            CHECK(steps < 200);
            CHECK(steps == static_cast<int>(reached.size()));
            for (const auto& s : d.page->spots()) {
                INFO("spot " << s.id);
                // What can be done with a line, and how a field is answered, changes with the line the keys are at.
                const bool of_line = s.id == kLess || s.id == kMore || (s.id >= kAddCondition && s.id <= kTextField);
                CHECK((!s.enabled || of_line || reached.contains(s.id)));
            }
            d.fields.key(Key::tab, true);
            CHECK(d.page->focus() != first);
        }
    }
}

TEST_CASE("editor, goals and events: a map is built with the mouse alone", "[ui][editor][rules]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1920, 540}}) {
        INFO("canvas " << canvas.w);
        RulesDesk d(canvas);
        const bool narrow = canvas.w < 960;
        // A goal at a star: the card, the star on the map, its name.
        d.hit(kAddRule);
        d.take("Settle or take a star");
        REQUIRE(d.rules().size() == 2);
        const std::string name = d.plan().tasks[1].name;
        d.narrow_to(2);
        d.hit(d.field(name));
        if (narrow) {
            CHECK(d.page->where().tab == Tab::map);
        }
        d.fields.click(star_map_at(d.desk->work->galaxy(), d.at(kMap).rect, 11));
        CHECK(d.plan().tasks[1].star == 11);
        d.hit(kNameField);
        d.fields.ctrl('a');
        d.fields.type("Lighthouse");
        CHECK(d.plan().tasks[1].name == "Lighthouse");
        playable(d);
        // An event: ships at that star, on turn 25.
        d.narrow_to(1);
        d.hit(kAddRule + 1);
        d.take("Help arrives: ships");
        REQUIRE(d.rules().size() == 3);
        REQUIRE(d.page->chosen()->ref == RuleRef{RuleKind::event, 0});
        d.narrow_to(2);
        d.hit(d.field("20"));
        d.hit(kMore);
        CHECK(d.page->chosen()->turn == 21);
        // The message is written; in a low window it has to be scrolled to.
        InputEvent wheel;
        wheel.type = InputEvent::Type::mouse_wheel;
        wheel.pos = middle(d.at(d.field("21")).rect);
        wheel.wheel = -20;
        d.fields.stack.handle(wheel);
        const auto all = d.page->spots();
        const auto text =
            std::ranges::find_if(all, [](const auto& s) { return s.id >= kRuleField && s.label.starts_with('"'); });
        REQUIRE(text != all.end());
        d.hit(text->id);
        CHECK(d.page->focus() == kTextField);
        d.fields.ctrl('a');
        d.fields.type("Here we are!");
        CHECK(d.short_of(2).find("Here we are!") != std::string::npos);
        playable(d);
        // One condition more, and it goes again.
        d.hit(kAddCondition);
        d.take("Two empires are at war");
        CHECK(d.short_of(2).find("at war") != std::string::npos);
        d.narrow_to(2);
        d.hit(kLineOut);
        CHECK(d.short_of(2).find("at war") == std::string::npos);
        playable(d);
        d.hit(kUndo);
        CHECK(d.short_of(2).find("at war") != std::string::npos);
        d.hit(kRemoveTask);
        CHECK(d.rules().size() == 2);
        // Back to the page of the guide it came from.
        while (dynamic_cast<MapRulesScreen*>(d.fields.stack.top()) != nullptr) {
            d.fields.key(Key::escape);
        }
        auto* guide = dynamic_cast<EditorScreen*>(d.fields.stack.top());
        REQUIRE(guide != nullptr);
        CHECK(guide->page() == EditorPage::tasks);
    }
}

TEST_CASE("editor, goals and events: the same with the keys alone, in the extended view", "[ui][editor][rules]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1920, 540}}) {
        INFO("canvas " << canvas.w);
        RulesDesk d(canvas);
        d.enter(kExtended);
        d.enter(kAddRule + 2);
        d.fields.type("lost");
        CHECK(d.page->rows().size() < 20);
        d.fields.key(Key::escape);
        CHECK(d.rules().size() == 1);
        // Ships that come, with a name; the map is lost with them.
        d.enter(kAddRule + 1);
        d.key_take("Ships appear");
        REQUIRE(d.rules().size() == 2);
        if (d.shows(kRulesTab)) {
            CHECK(d.page->where().tab == Tab::sentence);
        }
        d.enter(kAddMore);
        d.key_take("a name for them");
        d.enter(d.field("ships"));
        CHECK(d.page->focus() == kPick);
        d.fields.key(Key::escape);
        d.to(kNameField);
        d.fields.ctrl('a');
        d.fields.type("The old guard");
        CHECK(d.short_of(1).find("the old guard") != std::string::npos);
        playable(d);
        if (d.shows(kRulesTab)) {
            d.enter(kRulesTab + 1);
        }
        d.enter(kAddRule + 2);
        d.key_take("A group of ships is lost");
        REQUIRE(d.rules().size() == 3);
        CHECK(d.short_of(1).find("the old guard") != std::string::npos);
        playable(d);
        // A number for each level.
        if (d.shows(kRulesTab)) {
            d.enter(kRulesTab + 1);
        }
        d.to(kList);
        d.fields.key(Key::home);
        d.fields.key(Key::enter);
        const auto number = [&] {
            for (const auto& s : d.page->spots()) {
                if (s.id >= kRuleField && s.label.ends_with("systems")) {
                    return s.id;
                }
            }
            return 0;
        }();
        REQUIRE(number != 0);
        d.enter(number);
        CHECK(d.page->focus() == kMore);
        d.enter(kByLevel);
        d.to(kLevel + 2);
        d.fields.key(Key::enter);
        d.fields.type("7");
        CHECK(d.short_of(0).find("/ 7 systems") != std::string::npos);
        d.fields.ctrl('z');
        CHECK(d.short_of(0).find("/ 7 systems") == std::string::npos);
        d.fields.ctrl('y');
        CHECK(d.short_of(0).find("/ 7 systems") != std::string::npos);
        playable(d);
    }
}

TEST_CASE("editor, goals and events: a count is shown to the player, with the keys alone (#2927)",
          "[ui][editor][rules]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1920, 540}}) {
        INFO("canvas " << canvas.w);
        RulesDesk d(canvas);
        d.enter(kExtended);
        d.enter(kAddRule + 1);
        d.key_take("The story counts");
        REQUIRE(d.rules().size() == 2);
        d.enter(kAddMore);
        CHECK(std::ranges::none_of(d.page->rows(), [](const auto& r) { return r.text == "with a bar"; }));  // no name
        d.key_take("the player sees the count");
        d.enter(d.field("\"count\""));
        CHECK(d.page->focus() == kTextField);
        d.fields.ctrl('a');
        d.fields.type("Lamps lit");
        CHECK(d.short_of(1).find("shown as \"Lamps lit\"") != std::string::npos);
        playable(d);
        d.enter(kAddMore);
        d.key_take("with a bar");
        CHECK(d.short_of(1).find("at most 10") != std::string::npos);
        CHECK(d.short_of(1).find("with a bar") != std::string::npos);
        playable(d);
    }
}

TEST_CASE("editor, goals and events: the search of a list takes the umlauts", "[ui][editor][rules]") {
    RulesDesk d({1280, 720}, Language::german);
    d.hit(kAddCondition);
    const auto umlaut = [&](int latin1, bool shift) {
        InputEvent e;
        e.key = Key::other;
        e.character = static_cast<char>(latin1);
        e.shift = shift;
        d.fields.stack.handle(e);
    };
    const auto offers = [&](std::string_view title) {
        const auto& all = d.page->rows();
        return std::ranges::find(all, title, &MapRulesScreen::Row::text) != all.end();
    };
    for (const bool capital : {false, true}) {
        d.fields.type("f");
        umlaut(0xFC, capital);
        d.fields.type("hren");
        CHECK(offers("Zwei Reiche führen Krieg"));
        for (int n = 0; n < 4; ++n) {
            d.fields.key(Key::backspace);
        }
        d.fields.key(Key::backspace);  // the umlaut goes whole
        d.fields.type("hr");
        CHECK_FALSE(offers("Zwei Reiche führen Krieg"));  // "fhr" stands in none
        for (int n = 0; n < 3; ++n) {
            d.fields.key(Key::backspace);
        }
        CHECK(offers("Zwei Reiche führen Krieg"));
    }
}

TEST_CASE("editor, goals and events: what the simple view cannot change is closed for the mouse, too",
          "[ui][editor][rules]") {
    RulesDesk d({1280, 720});
    auto& work = *d.desk->work;
    const editor::Form& colonies = *editor::condition_form("colonies");
    const editor::Path when{std::string{"goals"}, std::size_t{1}, std::string{"when"}};
    const auto change = [&](const auto& make) { REQUIRE(work.change_rules("s", "map", make).fault.en.empty()); };
    change([&](const editor::RuleEdit& e) { return e.add_goal(colonies); });
    change([&](const editor::RuleEdit& e) { return e.add_field(when, *colonies.slot("place")); });
    d.take(d.short_of(1));
    const auto word = [&](std::string_view member) {
        for (const editor::RuleLine& line : d.rules().at(1).lines) {
            for (const editor::RulePiece& p : line.pieces) {
                if (p.slot != nullptr && p.slot->member == member) {
                    return p.text;
                }
            }
        }
        FAIL_CHECK("no field " << member);
        return std::string{};
    };
    const std::size_t steps = work.document().steps();
    d.hit(d.field(word("place")));
    CHECK_FALSE(d.shows(kOpenList));
    CHECK_FALSE(d.shows(kDropField));
    d.fields.click(star_map_at(work.galaxy(), d.at(kMap).rect, 11));
    CHECK(work.document().steps() == steps);
    // With the keys the sentence says the same, and the keys stay at the word.
    const int field = d.field(word("place"));
    d.to(field);
    d.fields.key(Key::enter);
    CHECK(d.page->focus() == field);
    // A list opened in the extended view goes when the simple one comes back.
    d.hit(kExtended);
    d.hit(d.field(word("place")));
    d.hit(kOpenList);
    REQUIRE(d.page->where().open == RulesPlace::Open::value);
    d.hit(kExtended);
    CHECK(d.page->where().open == RulesPlace::Open::none);
    // A number for each level: only the way back to one number.
    change([&](const editor::RuleEdit& e) { return e.set_levels(when, *colonies.slot("count"), true); });
    d.hit(d.field(word("count")));
    CHECK_FALSE(d.shows(kLess));
    CHECK_FALSE(d.shows(kMore));
    CHECK(d.shows(kByLevel));
}

TEST_CASE("editor, goals and events: Delete on a word of the head takes no condition", "[ui][editor][rules]") {
    RulesDesk d({1280, 720});
    d.hit(kExtended);
    // A goal with nothing behind its conditions (no turn until which), and with two of them, so that one could go.
    REQUIRE(
        d.desk->work
            ->change_rules("s", "map",
                           [](const editor::RuleEdit& e) { return e.add_goal(*editor::condition_form("treasury")); })
            .fault.en.empty());
    d.take(d.short_of(1));
    d.hit(kAddCondition);
    d.take("Two empires are at war");
    const std::string words = d.short_of(1);
    const std::size_t steps = d.desk->work->document().steps();
    d.to(d.field("must"));
    d.fields.key(Key::del);
    CHECK(d.short_of(1) == words);
    CHECK(d.desk->work->document().steps() == steps);
}

TEST_CASE("editor, goals and events: a mark is pulled to another turn, in one step, and let go",
          "[ui][editor][rules]") {
    using Type = InputEvent::Type;
    RulesDesk d({1280, 720});
    auto& work = *d.desk->work;
    for (int n = 0; n < 2; ++n) {
        REQUIRE(work.change_rules("e", "map",
                                  [](const editor::RuleEdit& e) { return e.add_event(editor::EventCard::message); })
                    .fault.en.empty());
    }
    const RuleRef first{RuleKind::event, 0}, second{RuleKind::event, 1};
    REQUIRE(d.page->mark_rect(first).has_value());
    CHECK(d.page->mark_rect(first)->y != d.page->mark_rect(second)->y);  // both turn 20: one above the other
    const std::size_t steps = work.document().steps();
    const render::Point from = middle(*d.page->mark_rect(first));
    const auto pull = [&](std::int32_t by) {
        d.mouse(Type::mouse_down, from);
        d.mouse(Type::mouse_move, {from.x + by / 2, from.y});
        d.mouse(Type::mouse_move, {from.x + by, from.y + 60});  // the pointer may leave the line
    };
    // Keys wait while it is held, and Escape lets it go.
    pull(100);
    d.fields.key(Key::del);
    d.fields.ctrl('z');
    CHECK(work.document().steps() == steps);
    d.fields.key(Key::escape);
    d.mouse(Type::mouse_up, {from.x + 100, from.y});
    CHECK(d.rules()[1].turn == 20);
    CHECK(work.document().steps() == steps);
    CHECK(dynamic_cast<MapRulesScreen*>(d.fields.stack.top()) == d.page);
    // The window loses the button.
    pull(100);
    d.page->press_lost();
    d.mouse(Type::mouse_up, {from.x + 100, from.y});
    CHECK(d.rules()[1].turn == 20);
    // A click without a pull only chooses.
    d.mouse(Type::mouse_down, from);
    d.mouse(Type::mouse_move, {from.x + 1, from.y});
    d.mouse(Type::mouse_up, {from.x + 1, from.y});
    CHECK(work.document().steps() == steps);
    CHECK(d.page->where().rule == first);
    // Two pulls are two steps.
    pull(100);
    d.mouse(Type::mouse_up, {from.x + 100, from.y});
    const int turn = d.rules()[1].turn;
    CHECK(turn > 22);
    CHECK(work.document().steps() == steps + 1);
    const render::Point now = middle(*d.page->mark_rect(first));
    d.mouse(Type::mouse_down, now);
    d.mouse(Type::mouse_move, {now.x - 60, now.y});
    d.mouse(Type::mouse_up, {now.x - 60, now.y});
    CHECK(d.rules()[1].turn < turn);
    CHECK(work.document().steps() == steps + 2);
    d.fields.ctrl('z');
    CHECK(d.rules()[1].turn == turn);
    d.fields.ctrl('z');
    CHECK(d.rules()[1].turn == 20);
    // With the keys: from mark to mark, and the chosen one moves.
    d.to(kTimeLine);
    d.fields.key(Key::right);
    d.fields.key(Key::right, true);
    d.fields.key(Key::right, true);
    CHECK(d.page->chosen()->turn == 22);
    CHECK(work.document().steps() == steps + 1);
    // Far to the left it is turn 1, never less.
    const render::Point again = middle(*d.page->mark_rect(d.page->chosen()->ref));
    d.mouse(Type::mouse_down, again);
    d.mouse(Type::mouse_move, {0, again.y});
    d.mouse(Type::mouse_up, {0, again.y});
    CHECK(d.page->chosen()->turn == 1);
    playable(d);
}

TEST_CASE(
    "editor, goals and events: an event some turns after a goal, with the mouse, and a talk with the keys (#2321)",
    "[ui][editor][rules]") {
    RulesDesk d({1280, 720});
    auto& work = *d.desk->work;
    for (const auto card : {editor::EventCard::message, editor::EventCard::money}) {
        REQUIRE(work.change_rules("e", "map", [&](const editor::RuleEdit& e) { return e.add_event(card); })
                    .fault.en.empty());
    }
    d.take(d.short_of(1));
    // In the simple view.
    d.hit(kAddCondition);
    d.take("Some turns after something");
    const auto word = [&](std::string_view member) {
        for (const editor::RuleLine& line : d.rules().at(1).lines) {
            for (const editor::RulePiece& p : line.pieces) {
                if (p.slot != nullptr && p.slot->member == member) {
                    return p.text;
                }
            }
        }
        FAIL_CHECK("no field " << member);
        return std::string{};
    };
    CHECK(d.rules()[1].simple);
    // The other event: the map's only goal wins it, so the page does not take that by itself (#2436).
    CHECK_FALSE(word("event").starts_with("the goal was reached: "));
    CHECK(word("turns") == "5 turns");
    d.hit(d.field("5 turns"));
    d.hit(kLess);
    CHECK(word("turns") == "4 turns");
    d.hit(d.field(word("event")));
    CHECK(d.page->where().open == RulesPlace::Open::value);
    REQUIRE(d.page->rows().size() == 2);
    CHECK(d.page->rows()[0].on);
    const std::string goal = d.page->rows()[1].text;
    CHECK(goal.starts_with("the goal was reached: "));
    d.take(goal);  // the author can
    CHECK(d.page->where().open == RulesPlace::Open::none);
    CHECK(word("event") == goal);
    playable(d);
    // The talk only in the extended one.
    d.hit(kAddCondition);
    const auto offers = [&] {
        return std::ranges::find(d.page->rows(), "The player opens a talk", &MapRulesScreen::Row::text) !=
               d.page->rows().end();
    };
    CHECK_FALSE(offers());
    d.fields.key(Key::escape);
    d.hit(kExtended);
    d.enter(kAddCondition);
    CHECK(offers());
    d.key_take("The player opens a talk");
    CHECK(word("who") == "the player");
    CHECK(word("whom") != "the player");
    CHECK_FALSE(d.rules()[1].simple);
    playable(d);
}

TEST_CASE("editor, goals and events: a turn above 9999 is shown as it is, its mark at the end of the line (#2202)",
          "[ui][editor][rules]") {
    RulesDesk d({1280, 720});
    auto& work = *d.desk->work;
    const auto change = [&](const auto& make) { REQUIRE(work.change_rules("s", "map", make).fault.en.empty()); };
    const editor::Slot& turn = *editor::condition_form("turn_reached")->slot("turn");
    const editor::Slot& until = *editor::goal_form().slot("until_turn");
    for (std::size_t n = 0; n < 2; ++n) {
        change([](const editor::RuleEdit& e) { return e.add_event(editor::EventCard::message); });
    }
    const auto when = [](std::size_t n) { return editor::Path{std::string{"triggers"}, n, std::string{"when"}}; };
    const editor::Path goal{std::string{"goals"}, std::size_t{0}};
    change([&](const editor::RuleEdit& e) { return e.set_number(when(0), turn, {}, 12345); });
    change([&](const editor::RuleEdit& e) { return e.set_number(when(1), turn, {}, turn.most); });
    change([&](const editor::RuleEdit& e) { return e.add_field(goal, until); });
    change([&](const editor::RuleEdit& e) { return e.set_number(goal, until, {}, 20000); });
    REQUIRE(d.rules().size() == 3);
    CHECK(d.rules()[0].until == 20000);
    CHECK(d.rules()[1].turn == 12345);
    CHECK(d.rules()[2].turn == turn.most);
    CHECK(d.short_of(1).starts_with("Turn 12345:"));
    CHECK(d.short_of(2).starts_with("Turn 1000000000:"));
    const render::Rect line = d.at(kTimeLine).rect;
    for (const RuleRef& ref : {RuleRef{RuleKind::goal, 0}, RuleRef{RuleKind::event, 0}, RuleRef{RuleKind::event, 1}}) {
        const auto mark = d.page->mark_rect(ref);
        REQUIRE(mark.has_value());
        CHECK(line.contains(middle(*mark)));
    }
    // With the keys the event moves on from its own turn.
    d.take(d.short_of(1));
    d.to(kTimeLine);
    d.fields.key(Key::right, true);
    CHECK(d.rules()[1].turn == 12346);
    playable(d);
}

TEST_CASE("editor, goals and events: whatever is held when the window loses the focus is forgotten (#1507)",
          "[ui][editor][rules][lost-press]") {
    RulesDesk d({1280, 720});
    auto& work = *d.desk->work;
    REQUIRE(
        work.change_rules("e", "map", [](const editor::RuleEdit& e) { return e.add_event(editor::EventCard::help); })
            .fault.en.empty());
    const RuleRef event{RuleKind::event, 0};
    d.take(d.short_of(1));
    lost_press::More more;
    more.canvas = {1280, 720};
    more.grid = false;
    int acts = 0;
    more.acts = [&] { return acts + static_cast<int>(work.document().steps()); };
    more.shows = [&](const Screen& screen) {
        const auto& page = dynamic_cast<const MapRulesScreen&>(screen);
        const auto mark = page.mark_rect(event);
        return std::format("{} {} {} {}", page.focus(), static_cast<int>(page.where().open), page.where().member,
                           mark ? mark->x : -1);
    };
    for (const auto& s : d.page->spots()) {
        if (s.id != kMap && s.id != kList && s.id != kTimeLine) {
            more.points.push_back(middle(s.rect));
        }
    }
    more.points.push_back(middle(*d.page->mark_rect(event)));  // pulled along the time line
    lost_press::check<MapRulesScreen>(
        [&] {
            d.desk->place = {.page = EditorPage::rules};
            d.desk->place.rules.station = "map";
            d.desk->place.rules.rule = event;
            EditorHost host;
            host.play = host.leave = [&acts] {
                ++acts;
                return Transition::stay();
            };
            return std::make_unique<MapRulesScreen>(nullptr, nullptr, d.desk, Language::english, std::move(host));
        },
        more);
}

TEST_CASE("editor, goals and events: what is typed stays, whatever comes between", "[ui][editor][rules]") {
    RulesDesk d({1280, 720});
    auto& work = *d.desk->work;
    REQUIRE(
        work.change_rules("e", "map", [](const editor::RuleEdit& e) { return e.add_event(editor::EventCard::message); })
            .fault.en.empty());
    d.take(d.short_of(1));
    const auto text_id = [&] {
        const auto all = d.page->spots();
        const auto s =
            std::ranges::find_if(all, [](const auto& x) { return x.id >= kRuleField && x.label.starts_with('"'); });
        REQUIRE(s != all.end());
        return s->id;
    };
    d.hit(text_id());
    d.fields.ctrl('a');
    d.fields.type("One");
    // Another canvas, larger letters: the keys still write into the same text.
    d.fields.stack.set_canvas({640, 480}, {.now = true});
    CHECK(d.page->focus() == kTextField);
    CHECK(d.shows(kTextField));
    d.fields.type(" two");
    {
        const LargeBoxes boxes(true);
        d.fields.type(" three");
        CHECK(d.shows(kTextField));
    }
    d.fields.stack.set_canvas({1920, 540}, {.now = true});
    d.fields.type(" four");
    CHECK(d.short_of(1).find("One two three four") != std::string::npos);
    // All of it is one step.
    d.fields.ctrl('z');
    CHECK(d.short_of(1).find("A message has come in.") != std::string::npos);
    d.fields.ctrl('y');
    CHECK(d.short_of(1).find("One two three four") != std::string::npos);
    // Left empty it gets the program's words again: the game takes no empty text.
    d.hit(text_id());
    d.fields.ctrl('a');
    d.fields.key(Key::backspace);
    d.fields.key(Key::tab);
    playable(d);
    CHECK(d.short_of(1).find("A message has come in.") != std::string::npos);
    // The view changes nothing.
    const std::size_t steps = work.document().steps();
    d.hit(kExtended);
    d.hit(kExtended);
    CHECK(work.document().steps() == steps);
}

TEST_CASE("editor, goals and events: what is missing is shown and repaired with one press", "[ui][editor][rules]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 720}}) {
        RulesDesk d(canvas);
        d.hit(kAddRule + 1);
        d.take("A new goal appears");
        REQUIRE(d.rules().size() == 3);
        d.narrow_to(1);
        d.take(d.short_of(1));
        d.hit(kRemoveTask);  // the goal goes, the event still speaks of it
        CHECK_FALSE(d.can_be_played());
        CHECK_FALSE(d.at(kPlay).enabled);
        CHECK(d.page->status().find("goal") != std::string::npos);
        d.hit(chart_spot::kShowMe);
        CHECK(d.page->where().rule == RuleRef{RuleKind::event, 0});
        d.hit(kRepair);
        playable(d);
        CHECK(d.at(kPlay).enabled);
        d.hit(kPlay);
        CHECK(d.played == 1);
    }
}

TEST_CASE("editor, goals and events: a click into a long text stays at its line (#2571)", "[ui][editor][rules]") {
    RulesDesk d({1280, 720});
    auto& work = *d.desk->work;
    REQUIRE(
        work.change_rules("e", "map", [](const editor::RuleEdit& e) { return e.add_event(editor::EventCard::message); })
            .fault.en.empty());
    d.take(d.short_of(1));
    const auto all = d.page->spots();
    const auto open =
        std::ranges::find_if(all, [](const auto& x) { return x.id >= kRuleField && x.label.starts_with('"'); });
    REQUIRE(open != all.end());
    d.hit(open->id);
    d.fields.ctrl('a');
    d.fields.clipboard = "line 0";
    for (int n = 1; n < 40; ++n) {
        d.fields.clipboard += "\nline " + std::to_string(n);
    }
    d.fields.ctrl('v');
    for (int n = 0; n < 200 && d.page->focus() == kTextField; ++n) {
        d.fields.key(Key::tab);
    }
    REQUIRE(d.page->focus() != kTextField);
    const render::Rect field = d.at(kTextField).rect;
    d.desk->place.rules.first_line = 0;  // the first lines are in sight
    d.fields.click({field.x + 4, field.y + 6});
    d.fields.type("X");
    const auto texts = work.text_table().rows;
    CHECK(std::ranges::any_of(texts, [](const editor::TextRow& r) { return r.words.starts_with("Xline 0\n"); }));
}

// The message of an undo stands where "Show me" and the repair stood.
TEST_CASE("editor, goals and events: the keys leave a button that a message takes away", "[ui][editor][rules]") {
    for (const int button : {chart_spot::kShowMe, kRepair}) {
        INFO("button " << button);
        RulesDesk d({1280, 720});
        d.hit(kAddRule + 1);
        d.take("A new goal appears");
        d.narrow_to(1);
        d.take(d.short_of(1));
        d.hit(kRemoveTask);  // the event still speaks of the goal that is gone
        d.hit(kAddRule + 1);
        d.take("Help arrives: ships");  // one more step, which is taken back: what is wrong stays
        for (int n = 0; n < 120 && d.page->focus() != button; ++n) {
            d.fields.key(Key::tab);
        }
        REQUIRE(d.page->focus() == button);
        d.fields.ctrl('z');
        CHECK(d.page->status().find("Taken back") != std::string::npos);
        REQUIRE_FALSE(d.page->work().points().empty());
        const auto now = d.page->spots();
        const auto at = std::ranges::find(now, d.page->focus(), &MapRulesScreen::Spot::id);
        REQUIRE(at != now.end());
        CHECK(at->enabled);
    }
}

TEST_CASE("editor, goals and events: very many of them stay in reach and quick to choose", "[ui][editor][rules]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{3840, 1080}}) {
        RulesDesk d(canvas);
        auto& work = *d.desk->work;
        const editor::Form& message = *editor::effect_form("message");
        for (std::size_t n = 0; n < editor::kMostRuleEvents; ++n) {
            REQUIRE(work.change_rules("e", "map", [&](const editor::RuleEdit& e) { return e.add_event(message); })
                        .fault.en.empty());
        }
        CHECK_FALSE(work.change_rules("e", "map", [&](const editor::RuleEdit& e) { return e.add_event(message); })
                        .fault.en.empty());
        d.narrow_to(1);
        CHECK_FALSE(d.at(kAddRule + 1).enabled);
        d.to(kList);
        d.fields.key(Key::end);
        CHECK(d.page->where().rule == RuleRef{RuleKind::event, editor::kMostRuleEvents - 1});
        CHECK(d.page->row_rect(d.page->rows().size() - 1).has_value());
        d.fields.key(Key::home);
        CHECK(d.page->where().rule == RuleRef{RuleKind::goal, 0});
        CHECK(d.page->row_rect(1).has_value());
        d.take(d.page->rows()[100].text);
        playable(d);
    }
}

TEST_CASE("editor, goals and events: a map made by hand is opened from the chart", "[ui][editor][rules]") {
    RulesDesk d({1280, 720});
    auto& work = *d.desk->work;
    // More than the guide can show: five opponents.
    editor::Document document = work.document();
    const editor::Path empires{std::string{"campaign.json"}, std::string{"nodes"}, std::size_t{0},
                               std::string{"empires"}};
    std::vector<editor::Command> more;
    for (const int race : {1, 2, 3, 4}) {
        JsonValue e;
        e.type = JsonValue::Type::object;
        e.members.push_back({"id", editor::text_value("rival_" + std::to_string(race + 1))});
        e.members.push_back({"control", editor::text_value("computer")});
        e.members.push_back({"race", editor::number_value(race)});
        editor::Path at = empires;
        at.emplace_back(editor::kAtEnd);
        at.back() = std::size_t{document.find(empires)->items.size() + more.size()};
        more.push_back(editor::insert_value(at, e));
    }
    REQUIRE(document.change("hand", more).has_value());
    const auto root = unique_root("rules-hand");
    const auto folder = editor::work_folder(root) / "hand";
    for (const auto& [name, text] : document.files().files) {
        std::filesystem::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
    }
    auto opened = editor::Work::open(folder, root, made_up_look());
    REQUIRE(opened.has_value());
    auto desk = std::make_shared<EditorDesk>();
    desk->work = std::move(*opened);
    desk->place.page = EditorPage::chart;
    FieldStack fields{false};
    fields.stack.push(std::make_unique<Above>());
    fields.stack.set_canvas({1280, 720}, {.now = true});
    auto& chart = fields.open<ChartScreen>(nullptr, nullptr, desk, Language::english, EditorHost{});
    fields.stack.tick();
    const auto all = chart.spots();
    const auto goals = std::ranges::find(all, chart_spot::kMapPage + 2, &EditorScreen::Spot::id);
    REQUIRE(goals != all.end());
    fields.click(middle(goals->rect));
    auto* page = dynamic_cast<MapRulesScreen*>(fields.stack.top());
    REQUIRE(page != nullptr);
    CHECK(page->rules().size() == 1);
    fields.key(Key::escape);
    CHECK(dynamic_cast<ChartScreen*>(fields.stack.top()) != nullptr);
}

TEST_CASE("editor, goals and events: any clicks and keys in any order", "[ui][editor][rules][random]") {
    using Type = InputEvent::Type;
    int steps_made = 0;
    for (unsigned seed = 0; seed < 60; ++seed) {
        std::minstd_rand random(seed + 7);
        const auto pick = [&](std::size_t count) {
            return static_cast<std::size_t>(random()) % std::max<std::size_t>(count, 1);
        };
        RulesDesk d(kCanvases[seed % kCanvases.size()], seed % 2 == 0 ? Language::english : Language::german);
        std::string last;
        std::size_t steps = 0;
        for (int n = 0; n < 220; ++n) {
            const std::size_t now_steps = d.desk->work->document().steps();
            steps_made += now_steps > steps ? 1 : 0;
            steps = now_steps;
            d.page = dynamic_cast<MapRulesScreen*>(d.fields.stack.top());
            if (dynamic_cast<CheckScreen*>(d.fields.stack.top()) != nullptr) {  // its BACK leads here again
                d.fields.key(Key::escape);
                d.page = dynamic_cast<MapRulesScreen*>(d.fields.stack.top());
                INFO("seed " << seed << ", " << n << ": back from the check after " << last);
                REQUIRE(d.page != nullptr);
            }
            if (d.page == nullptr) {  // left: back into it
                if (dynamic_cast<EditorScreen*>(d.fields.stack.top()) == nullptr) {
                    break;
                }
                d.screen = dynamic_cast<EditorScreen*>(d.fields.stack.top());
                if (d.screen->page() != EditorPage::tasks) {
                    break;
                }
                d.press(kRulesPage);
                d.top();
            }
            const auto all = d.page->spots();
            const std::size_t what = pick(12);
            const auto& spot = all[pick(all.size())];
            const render::Point p{spot.rect.x + static_cast<std::int32_t>(pick(static_cast<std::size_t>(spot.rect.w))),
                                  spot.rect.y + static_cast<std::int32_t>(pick(static_cast<std::size_t>(spot.rect.h)))};
            last = std::to_string(what) + " at " + std::to_string(spot.id);
            INFO("seed " << seed << ", " << n << ": " << last);
            if (what < 5) {
                if (spot.id != kBack) {
                    d.fields.click(p);
                }
            } else if (what == 5) {
                d.mouse(Type::mouse_down, p);
                d.mouse(Type::mouse_move, {p.x + static_cast<std::int32_t>(pick(200)) - 100, p.y});
                if (pick(3) == 0) {
                    d.fields.key(pick(2) == 0 ? Key::escape : Key::del);
                }
                d.mouse(Type::mouse_up, {p.x + static_cast<std::int32_t>(pick(200)) - 100, p.y});
            } else if (what == 6) {
                d.fields.stack.set_canvas(kCanvases[pick(kCanvases.size())], {.now = true});
            } else if (what == 7) {
                d.fields.ctrl(pick(3) == 0 ? 'y' : 'z');
            } else if (what == 8) {
                d.fields.type(pick(2) == 0 ? "17" : "Mara 2");
            } else {
                constexpr std::array kKeys{Key::tab,     Key::tab,       Key::enter, Key::up,
                                           Key::down,    Key::left,      Key::right, Key::backspace,
                                           Key::page_up, Key::page_down, Key::del,   Key::enter};
                // One draw after the other: as two arguments every compiler would draw them in an order of its own.
                const Key drawn = kKeys[pick(kKeys.size())];
                const bool held = pick(4) == 0;
                d.fields.key(drawn, held);
            }
            d.page = dynamic_cast<MapRulesScreen*>(d.fields.stack.top());
            if (d.page == nullptr) {
                continue;
            }
            // The keys always stand on something, and the page says what the game would say.
            const bool stop = std::ranges::any_of(
                d.page->work().points(), [](const editor::Point& x) { return x.kind == editor::Advice::Kind::stop; });
            if (n % 10 == 0 && !d.page->takes_text()) {
                CHECK((stop || d.can_be_played()));
            }
            const auto now = d.page->spots();
            const int focus = d.page->focus();
            INFO("the keys are at " << focus << ", the line says: " << d.page->status());
            CHECK((focus >= kHandle || std::ranges::find(now, focus, &MapRulesScreen::Spot::id) != now.end()));
        }
        d.desk->work->finish_typing();
        while (d.desk->work->undo()) {
        }
        playable(d);
    }
    CHECK(steps_made > 300);
}
