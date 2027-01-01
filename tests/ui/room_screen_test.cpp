// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Somebody speaks in a room or beside a portrait (#1937): pages, name, keys and mouse, Escape, the animation, larger
// letters. Made-up fonts and pictures.
#include "openmoo2/ui/room_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/ui/box_zoom.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/screen_chain.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// Every letter is 9 wide with 1 between and a filled block, the space 5.
std::shared_ptr<const render::FontSet> test_fonts() {
    auto set = std::make_shared<render::FontSet>();
    for (render::FontFace& face : set->faces) {
        face.height = 13;
        face.hspace = 1;
        face.vspace = 4;
        for (int c = '-'; c <= 'Z'; ++c) {
            face.advance[static_cast<std::size_t>(c)] = 9;
            for (std::int16_t y = 0; y < 13; ++y) {
                for (std::int16_t x = 0; x < 9; ++x) {
                    face.glyphs[static_cast<std::size_t>(c)].push_back({x, y, 1});
                }
            }
        }
        face.advance[' '] = 5;
    }
    return set;
}

// A picture of the whole screen in one colour.
std::shared_ptr<const render::Sprite> sheet(std::uint8_t colour) {
    auto out = std::make_shared<render::Sprite>();
    out->size = ui::kScreenSize;
    out->coding = render::Sprite::Coding::raw;
    out->bytes.assign(640UL * 480UL, colour);
    return out;
}

std::shared_ptr<const ui::RoomArt> room(ui::RoomPlace place, std::size_t frames, std::size_t loop) {
    auto art = std::make_shared<ui::RoomArt>();
    art->place = place;
    art->race = 4;
    art->loop = loop;
    art->fonts = test_fonts();
    for (std::size_t f = 0; f < frames; ++f) {
        art->frames.push_back(sheet(static_cast<std::uint8_t>(10 + f)));
    }
    return art;
}

std::string words(int count) {
    std::string out;
    for (int i = 0; i < count; ++i) {
        out += i == 0 ? "WORDS" : " WORDS";
    }
    return out;
}

// The window alone in a stack, and what became of it.
struct Talk {
    int over = 0, left = 0;
    ui::ScreenStack stack{};

    ui::TalkHooks hooks() {
        return {.then =
                    [this] {
                        ++over;
                        return ui::Transition::stay();
                    },
                .leave =
                    [this] {
                        ++left;
                        return ui::Transition::stay();
                    }};
    }
    void open(std::unique_ptr<ui::Screen> screen) {
        stack.set_fade_speed(0);
        stack.push(std::move(screen));
    }
    void press(ui::Key key) {
        for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {  // as somebody who has read it
            stack.tick();
        }
        ui::InputEvent e;
        e.key = key;
        stack.handle(e);
    }
    void click(render::Point at) {
        for (int n = 0; n < ui::kMarkRestTicks && !stack.finished(); ++n) {
            stack.tick();  // a page takes no click before somebody can have read it (#2864)
        }
        quick_click(at);
    }
    void quick_click(render::Point at) {
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = at;
            if (!stack.finished()) {
                stack.handle(e);
            }
        }
    }
};

// Rows of the picture in which a letter stands.
std::pair<int, int> written(ui::Screen& screen, std::uint8_t background) {
    ui::Surface surface;
    screen.draw(surface);
    int first = 480, last = -1;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            if (surface.pixels().at({x, y}) != background) {
                first = std::min(first, y);
                last = std::max(last, y);
            }
        }
    }
    return {first, last};
}

}  // namespace

TEST_CASE("room: long words turn their pages, the name stands on each, and nothing is lost", "[ui]") {
    const auto fonts = test_fonts();
    for (const auto place :
         {ui::RoomPlace::audience, ui::RoomPlace::news, ui::RoomPlace::invaders, ui::RoomPlace::council}) {
        for (const bool larger : {false, true}) {
            const auto pages = ui::spoken_pages(*fonts, place, {{"WHO", words(80)}, {"", "SHORT"}}, larger);
            REQUIRE(pages.size() > 2);
            std::size_t letters = 0;
            for (const ui::SpokenPage& page : pages) {
                CHECK(page.lines.size() + (page.who.empty() ? 0U : 1U) <= ui::kRoomLines);
                CHECK_FALSE(page.lines.empty());
                for (const std::string& line : page.lines) {
                    letters += static_cast<std::size_t>(std::ranges::count(line, 'W'));
                }
            }
            CHECK(letters == 80);
            CHECK(pages.front().who == "WHO:");
            CHECK(pages[pages.size() - 2].who == "WHO:");
            CHECK(pages.back().who.empty());
            CHECK(pages.back().lines == std::vector<std::string>{"SHORT"});
        }
    }
    // The author's own page break; blank lines take no room; there is always a page.
    const auto parted = ui::spoken_pages(*fonts, ui::RoomPlace::news, {{"", "ONE\n\nTWO\n---\nTHREE\n---"}});
    REQUIRE(parted.size() == 2);
    CHECK(parted[0].lines == std::vector<std::string>{"ONE", "TWO"});
    CHECK(parted[1].lines == std::vector<std::string>{"THREE"});
    CHECK(ui::spoken_pages(*fonts, ui::RoomPlace::news, {}).size() == 1);
}

TEST_CASE("room: a name too wide for a row stands before the words, whole and once", "[ui]") {
    const auto fonts = test_fonts();
    const std::string name = words(12);  // two rows of a room and three beside a portrait
    const auto count = [](const std::vector<ui::SpokenPage>& pages, char letter) {
        std::ptrdiff_t out = 0;
        for (const ui::SpokenPage& page : pages) {
            CHECK(page.who.empty());
            for (const std::string& line : page.lines) {
                out += std::ranges::count(line, letter);
            }
        }
        return out;
    };
    for (const bool larger : {false, true}) {
        const auto pages = ui::spoken_pages(*fonts, ui::RoomPlace::news, {{name, words(30)}}, larger);
        CHECK(count(pages, 'W') == 42);
        CHECK(count(pages, ':') == 1);
    }
    auto art = std::make_shared<ui::PortraitArt>();
    art->box = std::make_shared<ui::NoticeBoxArt>();
    art->fonts = fonts;
    const ui::PortraitBoxScreen portrait(art, "T", {{name, "ZERO"}}, {});
    CHECK(count(portrait.pages(), 'W') == 12);
    CHECK(count(portrait.pages(), 'Z') == 1);
    // What the author is told: the narrowest way it can be shown counts.
    CHECK(ui::speaker_fits(*fonts, false, words(4)));
    CHECK_FALSE(ui::speaker_fits(*fonts, false, words(6)));
    CHECK(ui::speaker_fits(*fonts, true, words(4)));
    CHECK_FALSE(ui::speaker_fits(*fonts, true, words(5)));
}

TEST_CASE("room: any key and a click go on, Escape leaves at once", "[ui]") {
    const std::vector<ui::SpokenLine> two{{"A", "ONE"}, {"B", "TWO"}};
    Talk keys;
    auto made = std::make_unique<ui::RoomScreen>(room(ui::RoomPlace::news, 3, 1), two, keys.hooks());
    const ui::RoomScreen* screen = made.get();
    keys.open(std::move(made));
    keys.press(ui::Key::space);
    CHECK(screen->page() == 1);
    CHECK(keys.over == 0);
    keys.press(ui::Key::enter);
    CHECK(keys.over == 1);
    CHECK(keys.left == 0);
    CHECK(keys.stack.finished());

    Talk mouse;
    mouse.open(std::make_unique<ui::RoomScreen>(room(ui::RoomPlace::council, 3, 1), two, mouse.hooks()));
    mouse.click({5, 5});
    CHECK(mouse.over == 0);
    mouse.quick_click({600, 400});  // the second click of a double click leaves the new page alone
    CHECK(mouse.over == 0);
    mouse.click({600, 400});
    CHECK(mouse.over == 1);

    Talk escape;
    escape.open(std::make_unique<ui::RoomScreen>(room(ui::RoomPlace::audience, 3, 1), two, escape.hooks()));
    escape.press(ui::Key::escape);
    CHECK(escape.over == 0);
    CHECK(escape.left == 1);
    CHECK(escape.stack.finished());
}

TEST_CASE("room: a window behind it takes its place, and leaving without a hook goes on as well", "[ui]") {
    int over = 0;
    const ui::TalkHooks hooks{.then = [&over] {
        ++over;
        return ui::Transition::push(std::make_unique<ui::RoomScreen>(room(ui::RoomPlace::news, 1, 0),
                                                                     std::vector<ui::SpokenLine>{}, ui::TalkHooks{}));
    }};
    Talk talk;
    talk.open(
        std::make_unique<ui::RoomScreen>(room(ui::RoomPlace::council, 1, 0), std::vector<ui::SpokenLine>{}, hooks));
    talk.press(ui::Key::escape);
    CHECK(over == 1);
    CHECK(talk.stack.size() == 1);
    CHECK(talk.stack.top()->name() == "room-news");
}

// The pictures of the studio and of the hall name their last one as the one to go on with (#2407).
TEST_CASE("room: the studio and the hall go on after their last picture", "[ui]") {
    for (const auto place : {ui::RoomPlace::news, ui::RoomPlace::council}) {
        CAPTURE(static_cast<int>(place));
        ui::RoomScreen screen(room(place, 4, 3), {{"", "A"}}, {});
        std::vector<std::size_t> seen{screen.frame()};
        for (int tick = 0; tick < 70; ++tick) {
            (void)screen.tick();
            if (screen.frame() != seen.back()) {
                seen.push_back(screen.frame());
            }
        }
        REQUIRE(seen.size() > 1);
        seen.resize(std::min<std::size_t>(seen.size(), 10));
        CHECK(seen == std::vector<std::size_t>{0, 1, 2, 3, 1, 2, 3, 1, 2, 3});
    }
}

TEST_CASE("room: the animation goes round behind its entrance; without animations somebody is there", "[ui]") {
    // Two pictures of the entrance, then three of the speaker.
    ui::RoomScreen moving(room(ui::RoomPlace::invaders, 5, 2), {{"", "A"}}, {});
    std::vector<std::size_t> seen{moving.frame()};
    for (int tick = 0; tick < 100; ++tick) {
        (void)moving.tick();
        if (moving.frame() != seen.back()) {
            seen.push_back(moving.frame());
        }
    }
    REQUIRE(seen.size() > 9);
    seen.resize(9);
    CHECK(seen == std::vector<std::size_t>{0, 1, 2, 3, 4, 2, 3, 4, 2});
    ui::RoomScreen still(room(ui::RoomPlace::invaders, 5, 2), {{"", "A"}}, {}, false);
    CHECK(still.frame() == 2);
    (void)still.tick();
    CHECK(still.frame() == 2);
    // The studio and the hall show their first picture once.
    ui::RoomScreen hall(room(ui::RoomPlace::council, 3, 0), {{"", "A"}}, {});
    for (int tick = 0; tick < 7 * 5; ++tick) {
        (void)hall.tick();
    }
    CHECK(hall.frame() != 0);
    CHECK(moving.music_theme() == 0);
    CHECK(ui::RoomScreen(room(ui::RoomPlace::audience, 1, 0), {}, {}).music_theme() == 5);
}

TEST_CASE("room: the words stand inside the picture, larger ones are twice as high", "[ui]") {
    for (const auto place :
         {ui::RoomPlace::audience, ui::RoomPlace::news, ui::RoomPlace::invaders, ui::RoomPlace::council}) {
        const std::vector<ui::SpokenLine> most{{"WHO", words(200)}};
        ui::RoomScreen plain(room(place, 1, 0), most, {}, false);
        ui::RoomScreen larger(room(place, 1, 0), most, {}, false, true);
        const auto [first, last] = written(plain, 10);
        const auto [top, bottom] = written(larger, 10);
        CHECK(first > 380);
        CHECK(last < 479);
        CHECK(top > 300);
        CHECK(bottom < 480);
        CHECK(bottom - top > 3 * (last - first) / 2);
    }
}

TEST_CASE("portrait box: the words beside the portrait, page by page; it can be enlarged", "[ui]") {
    auto art = std::make_shared<ui::PortraitArt>();
    art->box = std::make_shared<ui::NoticeBoxArt>();
    art->fonts = test_fonts();
    Talk talk;
    auto made = std::make_unique<ui::PortraitBoxScreen>(
        art, "TITLE", std::vector<ui::SpokenLine>{{"WHO", "ONE"}, {"WHO", words(90)}}, talk.hooks());
    const ui::PortraitBoxScreen* screen = made.get();
    REQUIRE(screen->pages().size() == 3);
    talk.open(std::move(made));
    ui::Surface surface;
    talk.stack.draw(surface);
    talk.press(ui::Key::enter);
    talk.click({1, 1});
    CHECK(screen->page() == 2);
    talk.press(ui::Key::escape);
    CHECK(talk.left == 1);
    CHECK(talk.stack.finished());
    CHECK(ui::is_zoomable_box("portrait-box"));
}

TEST_CASE("titled box and chain: Escape leaves the story when there is one, else it closes as any key", "[ui]") {
    for (const bool story : {false, true}) {
        Talk talk;
        auto box = std::make_unique<ui::TitledBoxScreen>(nullptr, nullptr, "T", "TEXT");
        box->set_follow_up(talk.hooks().then);
        if (story) {
            box->set_leave(talk.hooks().leave);
        }
        talk.open(std::move(box));
        talk.press(ui::Key::escape);
        CHECK(talk.left == (story ? 1 : 0));
        CHECK(talk.over == (story ? 0 : 1));
    }
    Talk talk;
    std::vector<ui::ScreenChain::Stage> stages;
    for (int n = 0; n < 2; ++n) {
        stages.push_back([] { return std::make_unique<ui::TitledBoxScreen>(nullptr, nullptr, "T", "TEXT"); });
    }
    auto chain = std::make_unique<ui::ScreenChain>(std::move(stages));
    chain->set_leave([&talk] {
        ++talk.left;
        return ui::Transition::pop();
    });
    talk.open(std::move(chain));
    talk.press(ui::Key::enter);
    CHECK_FALSE(talk.stack.finished());
    talk.press(ui::Key::escape);
    CHECK(talk.left == 1);
    CHECK(talk.stack.finished());
}

namespace {
// A room with a question behind its words; `answers` = what was chosen, and then the talk goes on with `next`.
std::unique_ptr<ui::RoomScreen> asking(std::vector<ui::SpokenLine> lines, std::vector<std::size_t>& answers,
                                       std::function<ui::Transition()> next, bool there = false) {
    ui::TalkHooks hooks;
    hooks.ask = [&answers, next](const ui::TalkHooks::GoOn& go_on) {
        auto choose = [&answers, next, go_on](std::size_t option) {
            answers.push_back(option);
            go_on(next);
            return ui::Transition::pop();
        };
        return std::make_unique<ui::ChoiceBoxScreen>(
            ui::plain_notice_box_art(), test_fonts(),
            ui::ChoiceBoxScreen::Words{.title = "T", .text = "WELL", .back = "BACK", .next = "NEXT"},
            std::vector<ui::ChoiceOption>{{.text = "YES"}, {.text = "NO"}},
            ui::ChoiceBoxScreen::Hooks{.choose = choose}, ui::BoxPlace::screen);
    };
    return std::make_unique<ui::RoomScreen>(room(ui::RoomPlace::audience, 5, 2), lines, std::move(hooks), true, false,
                                            there);
}
}  // namespace

TEST_CASE("room: the question lies over the room, which goes on in place once it is answered", "[ui][campaign]") {
    std::vector<std::size_t> answers;
    const auto end = [] { return ui::Transition::stay(); };
    // The reply comes in the same room: nobody comes in again, and nothing fades.
    const auto reply = [&] {
        return ui::Transition::push(std::make_unique<ui::RoomScreen>(
            room(ui::RoomPlace::audience, 5, 2), std::vector<ui::SpokenLine>{{"", "GOOD"}},
            ui::TalkHooks{.then = [&] { return ui::Transition::push(asking({}, answers, end, true)); }}, true, false,
            true));
    };
    for (const bool mouse : {false, true}) {
        INFO(mouse);
        answers.clear();
        Talk talk;
        auto made = asking({{"A", "ONE"}, {"B", "TWO"}}, answers, reply);
        const ui::RoomScreen* screen = made.get();
        talk.open(std::move(made));
        const auto on = [&] { mouse ? talk.click({5, 5}) : talk.press(ui::Key::enter); };
        on();
        CHECK(screen->page() == 1);
        on();
        REQUIRE(talk.stack.size() == 2);
        CHECK(talk.stack.top()->name() == "choice-box");
        // The words are in the box now, and not under it.
        ui::Surface surface;
        const_cast<ui::RoomScreen*>(screen)->draw(surface);
        CHECK(std::ranges::all_of(surface.pixels().pixels(), [](std::uint8_t c) { return c >= 10; }));
        // Escape finds no way out here, and the box shows no button for it.
        const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(talk.stack.top());
        REQUIRE(box != nullptr);
        CHECK_FALSE(box->close_rect());
        talk.press(ui::Key::escape);
        CHECK(talk.stack.size() == 2);
        if (mouse) {
            for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {
                talk.stack.tick();
            }
            const auto no = box->option_rect(1);
            REQUIRE(no.has_value());
            talk.click({no->x + 5, no->y + 5});
        } else {
            for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {
                talk.stack.tick();
            }
            ui::InputEvent e;
            e.key = ui::Key::character;
            e.character = '2';
            talk.stack.handle(e);
        }
        CHECK(answers == std::vector<std::size_t>{1});
        CHECK(talk.stack.size() == 1);
        talk.stack.tick();
        const auto* there = dynamic_cast<const ui::RoomScreen*>(talk.stack.top());
        REQUIRE(there != nullptr);
        CHECK(there->there_already());
        CHECK(there->frame() >= 2);  // behind the entrance
        CHECK(there->pages().front().lines == std::vector<std::string>{"GOOD"});
        // A room without words asks at once.
        on();
        for (int n = 0; n < 3; ++n) {
            talk.stack.tick();
        }
        REQUIRE(talk.stack.size() == 2);
        CHECK(talk.stack.top()->name() == "choice-box");
    }
}

TEST_CASE("room: Escape leaves the words and stands before the question; quick clicks answer nothing",
          "[ui][campaign]") {
    std::vector<std::size_t> answers;
    const auto end = [] { return ui::Transition::stay(); };
    Talk talk;
    talk.open(asking({{"A", "ONE"}, {"B", "TWO"}}, answers, end));
    talk.press(ui::Key::escape);
    REQUIRE(talk.stack.size() == 2);
    CHECK(talk.stack.top()->name() == "choice-box");
    // Somebody clicks through the talk without a pause, at the place where the box has its first answer.
    Talk quick;
    quick.open(asking({{"A", "ONE"}, {"B", "TWO"}}, answers, end));
    for (int n = 0; n < 2 * ui::kMarkRestTicks; ++n) {
        quick.stack.tick();
    }
    const auto* over = dynamic_cast<const ui::ChoiceBoxScreen*>(talk.stack.top());
    REQUIRE(over != nullptr);
    const render::Rect yes = over->option_rect(0).value();
    for (int clicks = 1; clicks <= 6; ++clicks) {
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = {yes.x + 5, yes.y + 5};
            e.clicks = clicks;
            quick.stack.handle(e);
        }
        for (int n = 0; n < 6; ++n) {
            quick.stack.tick();
        }
    }
    CHECK(answers.empty());
    CHECK(quick.stack.size() == 2);
}

TEST_CASE("plain box: words can be read without a picture of the game", "[ui][campaign]") {
    ui::Surface surface;
    ui::draw_titled_box(surface, *ui::plain_notice_box_art(), *test_fonts(), "TITLE", "WORDS", ui::kNoticeTextBaseMap,
                        ui::BoxPlace::screen);
    std::size_t painted = 0;
    for (const std::uint8_t c : surface.pixels().pixels()) {
        painted += c != 0 ? 1U : 0U;
    }
    CHECK(painted > 0);
}
