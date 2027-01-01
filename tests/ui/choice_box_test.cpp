// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The box in which a campaign lets the player choose (#1778): its pages, the mouse alone, the keyboard alone, a closed
// option. Made-up fonts.
#include "openmoo2/ui/choice_box.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "key_walk.hpp"
#include "openmoo2/ui/box_zoom.hpp"

using namespace openmoo2;

namespace {

// Every letter is 4 wide with 1 between, the space 3: a line holds about 67 letters.
render::FontSet test_fonts() {
    render::FontSet set;
    for (render::FontFace& face : set.faces) {
        face.height = 13;
        face.hspace = 1;
        face.vspace = 2;
        for (int c = 'A'; c <= 'Z'; ++c) {
            face.advance[static_cast<std::size_t>(c)] = 4;
        }
        face.advance[' '] = 3;
    }
    return set;
}

std::string words(int count) {
    std::string out;
    for (int i = 0; i < count; ++i) {
        out += i == 0 ? "WORD" : " WORD";
    }
    return out;
}

const std::vector<ui::ChoiceOption> kThree{
    {.text = "ONE"}, {.text = "TWO", .reason = "WHY NOT", .open = false}, {.text = "THREE"}};

struct Box {
    std::vector<std::size_t> chosen{};
    int left = 0;
    ui::ChoiceBoxScreen* screen = nullptr;
    std::unique_ptr<test::KeyWalk> walk{};

    explicit Box(std::string text, std::vector<ui::ChoiceOption> options = kThree,
                 std::shared_ptr<const ui::NoticeBoxArt> art = nullptr) {
        auto made = std::make_unique<ui::ChoiceBoxScreen>(
            std::move(art), std::make_shared<render::FontSet>(test_fonts()),
            ui::ChoiceBoxScreen::Words{.title = "T", .text = std::move(text), .back = "BACK", .next = "NEXT"},
            std::move(options),
            ui::ChoiceBoxScreen::Hooks{.choose =
                                           [this](std::size_t option) {
                                               chosen.push_back(option);
                                               return ui::Transition::pop();
                                           },
                                       .leave =
                                           [this] {
                                               ++left;
                                               return ui::Transition::stay();
                                           }});
        screen = made.get();
        walk = std::make_unique<test::KeyWalk>(std::move(made));
    }
    void click(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            if (walk->stack.finished()) {
                return;
            }
            ui::InputEvent e;
            e.type = type;
            e.pos = at;
            e.button = button;
            walk->stack.handle(e);
        }
    }
    void click(const std::optional<render::Rect>& place) {
        REQUIRE(place.has_value());
        click(render::Point{place->x + place->w / 2, place->y + place->h / 2});
    }
};

}  // namespace

TEST_CASE("choice box: text and options on as few pages as they need", "[ui][box][campaign]") {
    const render::FontSet fonts = test_fonts();
    auto pages = ui::choice_pages(fonts, "TEXT", kThree);
    REQUIRE(pages.size() == 1);
    // The text, a gap, three options with a gap between, and the reason under the closed one.
    REQUIRE(pages[0].size() == 8);
    CHECK(pages[0][0].text == "TEXT");
    CHECK(pages[0][2].option == 0);
    CHECK(pages[0][2].first);
    CHECK(pages[0][4].option == 1);
    CHECK(pages[0][5].reason);
    CHECK(pages[0][5].text == "WHY NOT");
    CHECK(pages[0][7].option == 2);
    CHECK(ui::choice_pages(fonts, "", kThree)[0].front().option == 0);

    // Nothing is lost, however long the parts are, and no page has more lines than there is room for.
    for (const int text : {0, 40, 250, 700}) {
        for (const int option : {1, 60, 400}) {
            INFO(text << " words, options of " << option);
            const std::vector<ui::ChoiceOption> options{
                {.text = words(option)}, {.text = words(option), .reason = words(option), .open = false}};
            std::size_t letters = 0;
            std::vector<int> firsts(2, 0);
            for (const ui::ChoicePage& page : ui::choice_pages(fonts, words(text), options)) {
                CHECK(page.size() <= ui::kTitledBoxLines);
                CHECK_FALSE(page.empty());
                for (const ui::ChoiceLine& line : page) {
                    letters += static_cast<std::size_t>(std::ranges::count(line.text, 'W'));
                    if (line.first) {
                        ++firsts[static_cast<std::size_t>(line.option)];
                    }
                }
            }
            CHECK(letters == static_cast<std::size_t>(text + 3 * option));
            CHECK(firsts == std::vector<int>{1, 1});
        }
    }
}

// Where closing the box is an answer (#2845), it rests as the answers do: half a second, on every page anew.
TEST_CASE("choice box: closing that answers needs a rest before it", "[ui][box][mods]") {
    for (const bool answers : {false, true}) {
        INFO("closing is an answer: " << answers);
        int left = 0;
        ui::ChoiceBoxScreen box(nullptr, std::make_shared<render::FontSet>(test_fonts()),
                                {.title = "T", .text = words(500), .back = "B", .next = "N"}, kThree,
                                {.leave =
                                     [&left] {
                                         ++left;
                                         return ui::Transition::stay();
                                     },
                                 .leave_answers = answers});
        REQUIRE(box.pages().size() > 1);
        ui::InputEvent escape, wheel;
        escape.type = ui::InputEvent::Type::key_down;
        escape.key = ui::Key::escape;
        wheel.type = ui::InputEvent::Type::mouse_wheel;
        wheel.wheel = -1;
        for (int page = 1; page <= 2; ++page) {
            for (int n = 0; n < ui::ChoiceBoxScreen::kLongRestTicks; ++n) {
                (void)box.handle(escape);
                (void)box.tick();
            }
            CHECK(left == (answers ? 0 : page * ui::ChoiceBoxScreen::kLongRestTicks));
            (void)box.handle(wheel);
        }
        left = 0;
        for (int n = 0; n < ui::ChoiceBoxScreen::kLongRestTicks; ++n) {
            (void)box.tick();
        }
        (void)box.handle(escape);
        CHECK(left == 1);
    }
}

// What is to say about the options (#2845): below them on a single page, and never on a later page than the first.
TEST_CASE("choice box: a note about the options stands below them, or on the first page", "[ui][box][mods]") {
    const auto box = [](int count, const std::string& note, std::int32_t air = 0) {
        return ui::ChoiceBoxScreen(
            nullptr, std::make_shared<render::FontSet>(test_fonts()),
            {.title = "T", .text = words(count), .back = "B", .next = "N", .note = note, .air = air}, kThree, {});
    };
    const auto one = box(10, "NOTE");
    REQUIRE(one.pages().size() == 1);
    const ui::ChoicePage& page = one.pages().front();
    CHECK(page.back().text == "NOTE");
    CHECK(page.back().option == -1);
    CHECK(page.back().note);
    CHECK(std::ranges::count_if(page, &ui::ChoiceLine::note) == 1);
    CHECK(page[page.size() - 2].text.empty());
    CHECK(page[page.size() - 3].option == 2);
    CHECK(box(10, "").pages().front().size() + 2 == page.size());
    // It is no part of the last option: a click on it answers nothing.
    const render::Rect last = *one.option_rect(2);
    CHECK(last.y + last.h < one.option_rect(0)->y + static_cast<std::int32_t>(page.size()) * 15);
    // Every length of the text: one page with the note at its end, or the note at the very beginning.
    bool several = false;
    for (int count = 1; count < 400; ++count) {
        INFO(count << " words");
        const auto shown = box(count, "NOTE");
        const auto& pages = shown.pages();
        several = several || pages.size() > 1;
        const ui::ChoiceLine& line = pages.size() == 1 ? pages.front().back() : pages.front().front();
        CHECK(line.text == "NOTE");
        CHECK(line.note);
        std::ptrdiff_t notes = 0;
        for (const ui::ChoicePage& p : pages) {
            notes += std::ranges::count_if(p, &ui::ChoiceLine::note);
        }
        CHECK(notes == 1);
        for (const ui::ChoicePage& p : pages) {
            CHECK(p.size() <= ui::kTitledBoxLines);
        }
    }
    CHECK(several);
    // More air moves what is below the title, the answers with it.
    const auto airy = box(10, "NOTE", 8);
    const auto at = [](const ui::ChoiceBoxScreen& b) { return b.option_rect(1)->y - b.option_rect(0)->y; };
    CHECK(at(airy) == at(one));
    CHECK(airy.option_rect(0)->y == one.option_rect(0)->y + 4);  // the box is 8 rows higher and stays in the middle
}

TEST_CASE("choice box: the light lies a row above the field, so the letters stand in its middle (#2432)",
          "[ui][box][campaign][mark]") {
    const Box b("WORD");
    const ui::MarkFields fields = b.screen->mark_fields();
    REQUIRE(fields.lit_rows.size() == 2);  // the closed option has none
    REQUIRE(fields.places.size() >= 2);
    for (std::size_t i = 0; i < 2; ++i) {
        const render::Rect& place = fields.places[i];
        CHECK(fields.lit_rows[i] == render::Rect{place.x, place.y - 1, place.w, place.h});
        CHECK(fields.row_of(place) == fields.lit_rows[i]);
    }
}

TEST_CASE("choice box: the mouse alone", "[ui][box][campaign]") {
    Box box("TEXT");
    REQUIRE(box.screen->pages().size() == 1);
    // A click that was meant for the box before takes nothing.
    box.click(box.screen->option_rect(0));
    CHECK(box.chosen.empty());
    box.walk->wait(ui::kMarkRestTicks);
    box.click(box.screen->option_rect(1));  // closed
    box.click({5, 5});                      // beside the box
    const render::Rect third = *box.screen->option_rect(2);
    box.click({third.x + 5, third.y + 5}, ui::MouseButton::right);
    CHECK(box.chosen.empty());
    CHECK_FALSE(box.walk->stack.finished());
    box.click(third);
    CHECK(box.chosen == std::vector<std::size_t>{2});
    CHECK(box.walk->stack.finished());

    // Over the pages and back; on a page of text alone a click anywhere goes on.
    Box pages(words(500));
    REQUIRE(pages.screen->pages().size() >= 3);
    CHECK_FALSE(pages.screen->back_rect());
    pages.click({5, 5});
    CHECK(pages.screen->page() == 1);
    pages.click(pages.screen->back_rect());
    CHECK(pages.screen->page() == 0);
    while (pages.screen->next_rect()) {
        pages.click(pages.screen->next_rect());
    }
    CHECK(pages.screen->page() + 1 == pages.screen->pages().size());
    REQUIRE(pages.screen->option_rect(0));
    pages.click(pages.screen->option_rect(0));
    CHECK(pages.chosen.empty());  // the page has only just come
    pages.walk->wait(ui::kMarkRestTicks);
    pages.click(pages.screen->option_rect(0));
    CHECK(pages.chosen == std::vector<std::size_t>{0});
}

TEST_CASE("choice box: the keyboard alone", "[ui][box][campaign]") {
    Box box("TEXT");
    // Two places: the closed option is none.
    CHECK(box.screen->mark_fields().places.size() == 2);
    CHECK(test::arrows_reach_all(box.screen->mark_fields()));
    box.walk->choose(1);
    CHECK(box.chosen == std::vector<std::size_t>{2});

    Box numbers("TEXT");
    numbers.walk->letter('1');
    CHECK(numbers.chosen.empty());  // too soon
    numbers.walk->wait(ui::kMarkRestTicks);
    numbers.walk->letter('2');  // closed
    numbers.walk->letter('4');  // there is none
    CHECK(numbers.chosen.empty());
    numbers.walk->press({ui::Key::escape});
    CHECK(numbers.left == 1);
    CHECK_FALSE(numbers.walk->stack.finished());
    numbers.walk->letter('1');
    CHECK(numbers.chosen == std::vector<std::size_t>{0});

    Box pages(words(500));
    const std::size_t last = pages.screen->pages().size() - 1;
    numbers.walk.reset();
    pages.walk->wait(ui::kMarkRestTicks);
    pages.walk->letter('1');  // on another page
    CHECK(pages.chosen.empty());
    for (std::size_t n = 0; n < last; ++n) {
        CHECK(test::arrows_reach_all(pages.screen->mark_fields()));
        pages.walk->press({ui::Key::page_down});
    }
    CHECK(pages.screen->page() == last);
    pages.walk->press({ui::Key::page_up});
    CHECK(pages.screen->page() == last - 1);
    pages.walk->press({ui::Key::page_down});
    pages.walk->choose(0);
    CHECK(pages.chosen == std::vector<std::size_t>{0});
}

TEST_CASE("choice box: CLOSE asks to leave, as Escape does", "[ui][box][campaign]") {
    auto button = std::make_shared<render::Sprite>();
    button->size = {60, 20};
    auto art = std::make_shared<ui::NoticeBoxArt>();
    art->close[0] = button;
    for (const int text : {1, 500}) {
        Box box(words(text), kThree, art);
        REQUIRE(box.screen->close_rect());
        CHECK(test::arrows_reach_all(box.screen->mark_fields()));
        box.click(box.screen->close_rect());
        CHECK(box.left == 1);
        CHECK(box.screen->page() == 0);
        CHECK_FALSE(box.walk->stack.finished());
        CHECK(box.chosen.empty());
    }
}

TEST_CASE("choice box: the second half of a double click on NO is no answer", "[ui][box][campaign]") {
    // The question over the box: any click closes it.
    struct Question final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "question"; }
        [[nodiscard]] bool opaque() const noexcept override { return false; }
        ui::Transition handle(const ui::InputEvent& e) override {
            return e.type == ui::InputEvent::Type::mouse_down ? ui::Transition::pop() : ui::Transition::stay();
        }
        void draw(ui::Surface& /*surface*/) override {}
    };
    std::vector<std::size_t> chosen;
    auto made = std::make_unique<ui::ChoiceBoxScreen>(
        nullptr, std::make_shared<render::FontSet>(test_fonts()), ui::ChoiceBoxScreen::Words{.title = "T"}, kThree,
        ui::ChoiceBoxScreen::Hooks{.choose =
                                       [&](std::size_t option) {
                                           chosen.push_back(option);
                                           return ui::Transition::pop();
                                       },
                                   .leave = [] { return ui::Transition::push(std::make_unique<Question>()); }});
    const render::Rect first = *made->option_rect(0);
    test::KeyWalk walk(std::move(made));
    const auto click = [&](int clicks) {
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = {first.x + 5, first.y + 5};
            e.clicks = clicks;
            if (!walk.stack.finished()) {
                walk.stack.handle(e);
            }
        }
    };
    walk.wait(60);  // the player has read the box, and then the question
    walk.press({ui::Key::escape});
    REQUIRE(walk.stack.top()->name() == "question");
    walk.wait(60);
    click(1);
    REQUIRE(walk.stack.top()->name() == "choice-box");
    walk.wait(20);
    click(2);
    CHECK(chosen.empty());
    REQUIRE_FALSE(walk.stack.finished());
    walk.wait(30);
    click(1);
    CHECK(chosen == std::vector<std::size_t>{0});
}

TEST_CASE("choice box: quick clicks read through a long text and answer nothing at its end", "[ui][box][campaign]") {
    std::vector<std::size_t> chosen;
    auto made = std::make_unique<ui::ChoiceBoxScreen>(
        nullptr, std::make_shared<render::FontSet>(test_fonts()),
        ui::ChoiceBoxScreen::Words{.title = "T", .text = words(700)}, kThree,
        ui::ChoiceBoxScreen::Hooks{.choose =
                                       [&](std::size_t option) {
                                           chosen.push_back(option);
                                           return ui::Transition::pop();
                                       },
                                   .leave = [] { return ui::Transition::stay(); }});
    const ui::ChoiceBoxScreen& box = *made;
    const std::size_t last = box.pages().size() - 1;
    REQUIRE(last >= 2);
    test::KeyWalk walk(std::move(made));
    walk.wait(60);
    // The text has no buttons to aim at, so every click goes to the place of the first answer of the last page.
    std::size_t options_from = 0;
    while (std::ranges::none_of(box.pages()[options_from], [](const ui::ChoiceLine& l) { return l.option >= 0; })) {
        ++options_from;
    }
    REQUIRE(options_from >= 2);
    int clicks = 0;
    const auto click = [&](render::Point at) {
        ++clicks;
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = at;
            e.clicks = clicks;
            if (!walk.stack.finished()) {
                walk.stack.handle(e);
            }
        }
    };
    while (box.page() < options_from) {
        const std::size_t before = box.page();
        click({320, 200});
        REQUIRE(box.page() == before + 1);
    }
    std::optional<render::Rect> answer;
    for (std::size_t option = 0; option < kThree.size() && !answer; ++option) {
        answer = box.option_rect(option);
    }
    REQUIRE(answer.has_value());
    walk.wait(20);
    click({answer->x + 5, answer->y + 5});  // still the same series
    CHECK(chosen.empty());
    REQUIRE_FALSE(walk.stack.finished());
    clicks = 0;
    click({answer->x + 5, answer->y + 5});
    CHECK(chosen.size() == 1);
}

TEST_CASE("choice box: the second click of a double click on the box before turns no first page",
          "[ui][box][campaign]") {
    Box box(words(500));
    REQUIRE(box.screen->pages().size() > 1);
    const auto click_of = [&box](int clicks) {
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = {320, 200};
            e.clicks = clicks;
            box.walk->stack.handle(e);
        }
    };
    click_of(2);
    CHECK(box.screen->page() == 0);
    box.walk->wait(40);
    click_of(2);  // a slow double click: the system still counts it as one
    CHECK(box.screen->page() == 0);
    click_of(1);
    CHECK(box.screen->page() == 1);
}

TEST_CASE("choice box: Enter alone reads to the options", "[ui][box][campaign]") {
    Box box(words(500));
    for (std::size_t n = 0; n < 10 && box.screen->next_rect(); ++n) {
        box.walk->press({ui::Key::enter});
    }
    CHECK(box.screen->page() + 1 == box.screen->pages().size());
    CHECK(box.chosen.empty());
}

TEST_CASE("choice box: it stands on the picture with every number of options, also enlarged", "[ui][box][campaign]") {
    CHECK(ui::is_zoomable_box("choice-box"));
    for (const int length : {1, 90}) {
        std::vector<ui::ChoiceOption> options;
        for (int i = 0; i < 6; ++i) {
            options.push_back({.text = words(length)});
        }
        Box box(words(200), options);
        for (std::size_t page = 0; page < box.screen->pages().size(); ++page) {
            for (const render::Rect& place : box.screen->mark_fields().places) {
                CHECK(place.x >= 0);
                CHECK(place.y >= 0);
                CHECK(place.x + place.w <= 640);
                CHECK(place.y + place.h <= 480);
            }
            box.walk->press({ui::Key::page_down});
        }
    }
}
