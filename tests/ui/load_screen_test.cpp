// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's page LOAD (#1800): its pages, buttons and keys with a host that knows no files. No game data needed.
#include "openmoo2/ui/load_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "field_stack.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

// What the page asked for, and what it is told.
struct Told {
    std::vector<std::string> calls{};
    std::size_t games = 0;  // two or more: the page with the playthroughs comes first
    bool reading = false;
    std::size_t count = 3;
    std::optional<std::size_t> bright = 1;
    std::size_t folders = 2;
    bool can_take = true;
    bool more = false;
    std::optional<std::size_t> taken{};  // where the taken playthrough stands now
    bool can_go = true;                  // saves and playthroughs may be changed
    bool due = false;                    // a box has waited for a drive
    [[nodiscard]] std::string last() const { return calls.empty() ? std::string{} : calls.back(); }
};

class Host final : public LoadHost {
public:
    explicit Host(Told& told) : told_(told) {}
    bool changed() override { return std::exchange(told_.more, false); }
    LoadPage first_page() override { return told_.games > 1 || told_.reading ? LoadPage::games : LoadPage::saves; }
    LoadGames games() override { return {.games = std::vector<LoadGame>(told_.games, {.can_go = told_.can_go})}; }
    Transition delete_game(std::size_t game) override {
        told_.calls.push_back("delete game " + std::to_string(game));
        return Transition::stay();
    }
    Transition due() override { return told_.due ? Transition::quit() : Transition::stay(); }
    void take_game(std::size_t game) override { told_.calls.push_back("game " + std::to_string(game)); }
    std::optional<std::size_t> taken_game() const override { return told_.taken; }
    LoadLines saves() override {
        LoadLines out;
        for (std::size_t i = 0; i < told_.count; ++i) {
            out.lines.push_back({.row = {SaveRow::State::ready, "save", "", "", 0},
                                 .bright = told_.bright == i,
                                 .can_go = told_.can_go});
        }
        return out;
    }
    Transition load(std::size_t line) override {
        told_.calls.push_back("load " + std::to_string(line));
        return Transition::quit();
    }
    Transition delete_save(std::size_t line) override {
        told_.calls.push_back("delete " + std::to_string(line));
        return Transition::stay();
    }
    std::vector<LoadPlace> places() override { return {{"own", ""}, {"backups", ""}, {"choose", ""}}; }
    LoadPage take_place(std::size_t place) override {
        told_.calls.push_back("place " + std::to_string(place));
        return place == 2 ? LoadPage::folders : first_page();
    }
    FolderLines folder() override {
        FolderLines out;
        for (std::size_t i = 0; i < told_.folders; ++i) {
            out.lines.push_back({FolderLine::Kind::folder, "folder"});
        }
        out.lines.push_back({FolderLine::Kind::save, "SAVE1.GAM"});
        out.has_parent = true;
        out.can_take = told_.can_take;
        return out;
    }
    void enter_folder(std::size_t line) override { told_.calls.push_back("enter " + std::to_string(line)); }
    void leave_folder() override { told_.calls.emplace_back("up"); }
    void take_folder() override { told_.calls.emplace_back("take"); }

private:
    Told& told_;
};

std::unique_ptr<LoadScreen> make(Told& told, Language language = Language::english) {
    return std::make_unique<LoadScreen>(nullptr, std::make_unique<Host>(told), language);
}

InputEvent key(Key k, char c = 0) {
    InputEvent e;
    e.type = InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}

Transition click(LoadScreen& screen, render::Rect at, int clicks = 1, MouseButton button = MouseButton::left) {
    InputEvent e;
    e.button = button;
    e.clicks = clicks;
    e.pos = {at.x + at.w / 2, at.y + at.h / 2};
    e.type = InputEvent::Type::mouse_down;
    Transition down = screen.handle(e);
    e.type = InputEvent::Type::mouse_up;
    Transition up = screen.handle(e);
    return down.kind != Transition::Kind::stay ? std::move(down) : std::move(up);
}

// The left button, the middle one and CANCEL of the page that is open.
render::Rect button(const LoadScreen& page, int which) {
    const bool folders = page.page() == LoadPage::folders;
    return load_button_rect(page.page(), which == 2   ? LoadButton::cancel
                                         : which == 1 ? (folders ? LoadButton::up : LoadButton::folder)
                                         : folders    ? LoadButton::open
                                                      : LoadButton::load);
}

}  // namespace

TEST_CASE("load page: a click on a save loads it, LOAD the bright one, CANCEL closes", "[ui][load-page]") {
    Told told;
    const auto page = make(told);
    CHECK(click(*page, load_row_rect(LoadPage::saves, 2)).kind == Transition::Kind::quit);
    CHECK(told.last() == "load 2");
    CHECK(click(*page, load_row_rect(LoadPage::saves, 3)).kind == Transition::Kind::stay);  // nothing is there
    CHECK(click(*page, button(*page, 0)).kind == Transition::Kind::quit);
    CHECK(told.last() == "load 1");
    CHECK(page->handle(key(Key::character, 'l')).kind == Transition::Kind::quit);
    CHECK(click(*page, button(*page, 2)).kind == Transition::Kind::pop);
    CHECK(page->handle(key(Key::escape)).kind == Transition::Kind::pop);
    CHECK(click(*page, load_row_rect(LoadPage::saves, 0), 1, MouseButton::right).kind == Transition::Kind::pop);
    CHECK(told.calls.size() == 3);
}

TEST_CASE("load page: without a save that opens LOAD does nothing", "[ui][load-page]") {
    Told told{.count = 2, .bright = std::nullopt};
    const auto page = make(told);
    CHECK(click(*page, button(*page, 0)).kind == Transition::Kind::stay);
    CHECK(page->handle(key(Key::character, 'l')).kind == Transition::Kind::stay);
    CHECK(told.calls.empty());
    CHECK(page->click_sound({button(*page, 0).x + 5, button(*page, 0).y + 5}) == ClickSound::none);
}

TEST_CASE("load page: FOLDER leads to the places, and one of them to the folders", "[ui][load-page]") {
    Told told;
    const auto page = make(told);
    click(*page, button(*page, 1));
    REQUIRE(page->page() == LoadPage::places);
    click(*page, button(*page, 0));  // this page has CANCEL alone
    click(*page, button(*page, 1));
    CHECK(page->page() == LoadPage::places);
    CHECK(told.calls.empty());
    click(*page, load_row_rect(LoadPage::places, 1));
    CHECK(told.last() == "place 1");
    CHECK(page->page() == LoadPage::saves);
    page->handle(key(Key::character, 'f'));
    click(*page, load_row_rect(LoadPage::places, 2));
    REQUIRE(page->page() == LoadPage::folders);
    click(*page, load_row_rect(LoadPage::folders, 1));
    CHECK(told.last() == "enter 1");
    CHECK(page->page() == LoadPage::folders);
    click(*page, button(*page, 1));
    CHECK(told.last() == "up");
    page->handle(key(Key::backspace));
    CHECK(told.calls.size() == 5);
    SECTION("OPEN takes the folder") {
        click(*page, button(*page, 0));
        CHECK(told.last() == "take");
        CHECK(page->page() == LoadPage::saves);
    }
    SECTION("so does a click on one of its saves") {
        click(*page, load_row_rect(LoadPage::folders, 2));
        CHECK(told.last() == "take");
        CHECK(page->page() == LoadPage::saves);
    }
    SECTION("a folder that cannot be opened is not taken") {
        told.can_take = false;
        told.more = true;
        page->tick();
        click(*page, button(*page, 0));
        click(*page, load_row_rect(LoadPage::folders, 2));
        CHECK(told.last() == "up");
        CHECK(page->page() == LoadPage::folders);
    }
    SECTION("Escape goes back page by page and takes nothing") {
        CHECK(page->handle(key(Key::escape)).kind == Transition::Kind::stay);
        CHECK(page->page() == LoadPage::places);
        CHECK(page->handle(key(Key::escape)).kind == Transition::Kind::stay);
        CHECK(page->page() == LoadPage::saves);
        CHECK(told.calls.size() == 5);
        CHECK(page->handle(key(Key::escape)).kind == Transition::Kind::pop);
    }
}

TEST_CASE("load page: the letters follow the words of the buttons", "[ui][load-page]") {
    Told told;
    const auto page = make(told, Language::german);
    page->handle(key(Key::character, 'f'));
    CHECK(page->page() == LoadPage::saves);
    page->handle(key(Key::character, 'o'));  // Ordner
    REQUIRE(page->page() == LoadPage::places);
    page->handle(key(Key::character, 'a'));  // Abbrechen
    CHECK(page->page() == LoadPage::saves);
    // No letter stands for two buttons of a page.
    const auto english = make(told);
    english->handle(key(Key::character, 'f'));
    click(*english, load_row_rect(LoadPage::places, 2));
    REQUIRE(english->page() == LoadPage::folders);
    told.calls.clear();
    english->handle(key(Key::character, 'c'));  // Cancel
    CHECK(told.calls.empty());
    CHECK(english->page() == LoadPage::places);
    click(*english, load_row_rect(LoadPage::places, 2));
    english->handle(key(Key::character, 'o'));  // Open
    CHECK(told.last() == "take");
}

TEST_CASE("load page: the second half of a double click that opened a page does nothing on it", "[ui][load-page]") {
    Told told;
    const auto page = make(told);
    CHECK(click(*page, load_row_rect(LoadPage::saves, 0), 2).kind == Transition::Kind::stay);
    CHECK(told.calls.empty());
    CHECK(click(*page, load_row_rect(LoadPage::saves, 0)).kind == Transition::Kind::quit);
    click(*page, button(*page, 1));
    click(*page, load_row_rect(LoadPage::places, 2));
    REQUIRE(page->page() == LoadPage::folders);
    told.calls.clear();
    click(*page, load_row_rect(LoadPage::folders, 0));
    click(*page, load_row_rect(LoadPage::folders, 0), 2);  // the page of that folder stands there already
    CHECK(told.calls == std::vector<std::string>{"enter 0"});
}

TEST_CASE("load page: a long list scrolls and stays where it is while more is read", "[ui][load-page]") {
    Told told{.count = 25, .bright = std::nullopt};
    const auto page = make(told);
    InputEvent wheel;
    wheel.type = InputEvent::Type::mouse_wheel;
    wheel.button = MouseButton::middle;
    wheel.wheel = -1;
    wheel.pos = {200, 200};
    page->handle(wheel);
    const std::size_t first = page->first_line();
    CHECK(first > 0);
    told.count = 300;
    told.more = true;
    page->tick();
    CHECK(page->saves().lines.size() == 300);
    CHECK(page->first_line() == first);
    click(*page, load_row_rect(LoadPage::saves, 0));
    CHECK(told.last() == "load " + std::to_string(first));
    CHECK(page->scroll_list(1000) > 0);
    CHECK(page->first_line() == 290);
}

TEST_CASE("load page: it opens with the bright save in sight", "[ui][load-page]") {
    Told told{.count = 40, .bright = 30};
    const auto page = make(told);
    CHECK(page->first_line() == 21);
    const MarkFields fields = page->mark_fields();
    CHECK(fields.names.at(fields.first) == 30);
}

TEST_CASE("load page: everything can be done with keys alone, and Classic knows no mark", "[ui][load-page][marks]") {
    Told told{.count = 25, .bright = 0};
    auto made = make(told);
    LoadScreen& page = *made;
    test::KeyWalk walk(std::move(made));
    CHECK(test::arrows_reach_all(page.mark_fields()));
    walk.press({Key::down});  // shows the mark
    for (int n = 0; n < 12; ++n) {
        walk.press({Key::down});
    }
    CHECK(page.first_line() == 3);  // the list has moved along
    walk.press({Key::end, Key::down, Key::enter});
    REQUIRE(page.page() == LoadPage::places);
    CHECK(test::arrows_reach_all(page.mark_fields()));
    walk.press({Key::down, Key::down, Key::enter});
    REQUIRE(page.page() == LoadPage::folders);
    CHECK(test::arrows_reach_all(page.mark_fields()));
    walk.press({Key::enter});
    CHECK(told.last() == "enter 0");
    walk.press({Key::backspace});
    CHECK(told.last() == "up");
    walk.press({Key::escape, Key::escape});
    CHECK(page.page() == LoadPage::saves);
}

TEST_CASE("lost press: page LOAD (#1507)", "[ui][lost-press]") {
    Told told{.count = 40, .bright = 0};
    lost_press::check<LoadScreen>([&told] { return make(told); },
                                  {.acts = [&told] { return static_cast<int>(told.calls.size()); }});
}

TEST_CASE("playthroughs: a click chooses, LOAD or a double click opens, CANCEL comes back (#1802)", "[ui][load-page]") {
    Told told{.games = 5};
    const auto page = make(told);
    REQUIRE(page->page() == LoadPage::games);
    CHECK(page->chosen_game() == 0);
    CHECK(click(*page, load_row_rect(LoadPage::games, 1)).kind == Transition::Kind::stay);
    CHECK(page->chosen_game() == 1);
    CHECK(page->page() == LoadPage::games);
    CHECK(told.calls.empty());
    click(*page, button(*page, 0));
    CHECK(told.last() == "game 1");
    REQUIRE(page->page() == LoadPage::saves);
    CHECK(click(*page, button(*page, 2)).kind == Transition::Kind::stay);  // back to the playthroughs
    REQUIRE(page->page() == LoadPage::games);
    CHECK(page->chosen_game() == 1);
    // A double click on another one; the second click must be on the same.
    click(*page, load_row_rect(LoadPage::games, 2));
    click(*page, load_row_rect(LoadPage::games, 0), 2);
    CHECK(page->page() == LoadPage::games);
    click(*page, load_row_rect(LoadPage::games, 0), 2);
    CHECK(told.last() == "game 0");
    CHECK(page->page() == LoadPage::saves);
    CHECK(click(*page, load_row_rect(LoadPage::saves, 0), 3).kind == Transition::Kind::stay);  // one click too many
    page->handle(key(Key::escape));
    CHECK(page->handle(key(Key::escape)).kind == Transition::Kind::pop);
}

TEST_CASE("playthroughs: coming back the one he was in is bright, also when another one was saved meanwhile (#1802)",
          "[ui][load-page]") {
    Told told{.games = 3};
    const auto page = make(told);
    click(*page, button(*page, 0));
    REQUIRE(page->page() == LoadPage::saves);
    CHECK(told.last() == "game 0");
    told.taken = 1;  // the running game was saved before a load that failed, and stands first now
    click(*page, button(*page, 2));
    REQUIRE(page->page() == LoadPage::games);
    click(*page, button(*page, 0));
    CHECK(told.last() == "game 1");
}

TEST_CASE("playthroughs: the one he was in becomes bright when it is read again only later (#1802)",
          "[ui][load-page]") {
    Told told{.games = 3};
    const auto page = make(told);
    click(*page, button(*page, 0));
    REQUIRE(page->page() == LoadPage::saves);
    told.taken.reset();  // the folder is still being read
    click(*page, button(*page, 2));
    REQUIRE(page->page() == LoadPage::games);
    click(*page, button(*page, 1));  // FOLDER, and CANCEL again: what is owed stays owed
    REQUIRE(page->page() == LoadPage::places);
    click(*page, button(*page, 2));
    REQUIRE(page->page() == LoadPage::games);
    told.taken = 2;
    told.more = true;
    page->tick();
    click(*page, button(*page, 0));
    CHECK(told.last() == "game 2");
}

TEST_CASE("playthroughs: another place begins with its own ones (#1802)", "[ui][load-page]") {
    Told told{.games = 2};
    const auto page = make(told);
    click(*page, load_row_rect(LoadPage::games, 1));
    click(*page, button(*page, 1));
    REQUIRE(page->page() == LoadPage::places);
    page->handle(key(Key::escape));
    CHECK(page->page() == LoadPage::games);  // where FOLDER was pressed
    click(*page, button(*page, 1));
    click(*page, load_row_rect(LoadPage::places, 1));
    CHECK(page->page() == LoadPage::games);
    CHECK(page->chosen_game() == 0);
    told.games = 1;  // a place with one playthrough goes straight to its saves
    click(*page, button(*page, 1));
    click(*page, load_row_rect(LoadPage::places, 0));
    CHECK(page->page() == LoadPage::saves);
    CHECK(page->handle(key(Key::escape)).kind == Transition::Kind::pop);
}

TEST_CASE("playthroughs: once shown they stay, also when there is only one after all (#1802)", "[ui][load-page]") {
    Told told{.games = 1, .reading = true};
    const auto page = make(told);
    REQUIRE(page->page() == LoadPage::games);
    SECTION("the page does not change under his hand") {
        told.reading = false;
        told.more = true;
        page->tick();
        CHECK(page->page() == LoadPage::games);
        CHECK(click(*page, load_row_rect(LoadPage::games, 0)).kind == Transition::Kind::stay);
        CHECK(told.calls.empty());  // no save has slipped under the click
    }
    SECTION("CANCEL comes back to them, so other files stay in reach") {
        click(*page, button(*page, 0));
        REQUIRE(page->page() == LoadPage::saves);
        told.reading = false;
        told.more = true;
        page->tick();
        CHECK(page->handle(key(Key::escape)).kind == Transition::Kind::stay);
        CHECK(page->page() == LoadPage::games);
    }
}

TEST_CASE("playthroughs: with keys alone (#1802)", "[ui][load-page][marks]") {
    Told told{.games = 7};
    auto made = make(told);
    LoadScreen& page = *made;
    test::KeyWalk walk(std::move(made));
    CHECK(test::arrows_reach_all(page.mark_fields()));
    walk.press({Key::down, Key::down, Key::down, Key::down, Key::enter});  // the first one shows the mark
    CHECK(told.last() == "game 3");
    CHECK(page.page() == LoadPage::saves);
    walk.press({Key::escape});
    REQUIRE(page.page() == LoadPage::games);
    CHECK(page.mark_fields().names.at(page.mark_fields().first) == 3);
    walk.letter('l');
    CHECK(told.last() == "game 3");
}

TEST_CASE("lost press: playthroughs (#1507, #1802)", "[ui][lost-press]") {
    Told told{.games = 9};
    lost_press::check<LoadScreen>([&told] { return make(told); },
                                  {.acts = [&told] { return static_cast<int>(told.calls.size()); }});
}

TEST_CASE("load page: DELETE asks for the save that is clicked next, and loads none (#2976)", "[ui][load-page]") {
    Told told;
    const auto page = make(told);
    const render::Rect remove = load_button_rect(LoadPage::saves, LoadButton::remove);
    click(*page, remove);
    REQUIRE(page->deleting());
    CHECK(told.calls.empty());
    SECTION("a click on a save") {
        CHECK(click(*page, load_row_rect(LoadPage::saves, 2)).kind == Transition::Kind::stay);
        CHECK(told.calls == std::vector<std::string>{"delete 2"});
        CHECK_FALSE(page->deleting());
        click(*page, load_row_rect(LoadPage::saves, 2));  // and the next click loads again
        CHECK(told.last() == "load 2");
    }
    SECTION("LOAD and FOLDER wait meanwhile") {
        click(*page, button(*page, 0));
        click(*page, button(*page, 1));
        CHECK(page->page() == LoadPage::saves);
        CHECK(told.calls.empty());
    }
    SECTION("CANCEL, Escape, the right button and DELETE itself give it up, and the page stays") {
        const int way = GENERATE(0, 1, 2, 3);
        CAPTURE(way);
        Transition out = Transition::stay();
        if (way == 0) {
            out = click(*page, button(*page, 2));
        } else if (way == 1) {
            out = page->handle(key(Key::escape));
        } else if (way == 2) {
            out = click(*page, load_row_rect(LoadPage::saves, 1), 1, MouseButton::right);
        } else {
            out = click(*page, remove);
        }
        CHECK(out.kind == Transition::Kind::stay);
        CHECK_FALSE(page->deleting());
        CHECK(told.calls.empty());
    }
}

TEST_CASE("load page: where nothing may be changed DELETE does nothing (#2976)", "[ui][load-page]") {
    Told told{.can_go = false};
    const auto page = make(told);
    click(*page, load_button_rect(LoadPage::saves, LoadButton::remove));
    page->handle(key(Key::del));
    page->handle(key(Key::character, 'd'));
    CHECK_FALSE(page->deleting());
    CHECK(told.calls.empty());
}

TEST_CASE("load page: a save is deleted with keys alone (#2976)", "[ui][load-page][marks]") {
    Told told{.count = 25, .bright = 0};
    auto made = make(told);
    LoadScreen& page = *made;
    test::KeyWalk walk(std::move(made));
    walk.press({Key::del});
    REQUIRE(page.deleting());
    CHECK(test::arrows_reach_all(page.mark_fields()));
    walk.press({Key::down, Key::down, Key::enter});  // the first one shows the mark
    CHECK(told.calls == std::vector<std::string>{"delete 1"});
}

TEST_CASE("load page: every button of a page has a key of its own in both languages", "[ui][load-page]") {
    // LADEN and LÖSCHEN begin with the same letter.
    Told told;
    const auto page = make(told, Language::german);
    page->handle(key(Key::character, 's'));
    CHECK(page->deleting());
    page->handle(key(Key::character, 's'));
    page->handle(key(Key::character, 'l'));
    CHECK(told.last() == "load 1");
}

TEST_CASE("load page: the buttons of every page stand apart and inside the window", "[ui][load-page]") {
    for (const LoadPage page : {LoadPage::games, LoadPage::saves, LoadPage::places, LoadPage::folders}) {
        std::int32_t last = kLoadPanel.rect().x;
        for (const LoadButton b : load_buttons(page)) {
            const render::Rect r = load_button_rect(page, b);
            CHECK(r.x >= last + 10);
            last = r.x + r.w;
        }
        CHECK(last + 10 <= kLoadPanel.rect().x + kLoadPanel.rect().w);
    }
}

TEST_CASE("playthroughs: DELETE asks for the chosen one (#2973)", "[ui][load-page]") {
    Told told{.games = 4};
    const auto page = make(told);
    click(*page, load_row_rect(LoadPage::games, 2));
    const render::Rect remove = load_button_rect(LoadPage::games, LoadButton::remove);
    click(*page, remove);
    CHECK(told.last() == "delete game 2");
    page->handle(key(Key::del));
    CHECK(told.calls.size() == 2);
    CHECK_FALSE(page->deleting());
    // The last one in the list is gone: the one before it is chosen.
    told.games = 2;
    told.more = true;
    page->tick();
    CHECK(page->chosen_game() == 1);
    told.can_go = false;
    told.more = true;
    page->tick();
    click(*page, remove);
    CHECK(told.calls.size() == 2);
}

TEST_CASE("playthroughs: a question that had to wait for a drive comes by itself (#2973)", "[ui][load-page]") {
    Told told{.games = 2};
    const auto page = make(told);
    CHECK(page->tick().kind == Transition::Kind::stay);
    told.due = true;
    CHECK(page->tick().kind == Transition::Kind::quit);
}
