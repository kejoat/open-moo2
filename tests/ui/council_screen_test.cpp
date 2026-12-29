// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The council screen's stages without game data (issue #207, docs/re/council-screens.md): the opening and the speech
// need a click, the vote and the answer need a choice, a count without a result ends the meeting.
#include "openmoo2/ui/council_screen.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "held_walk.hpp"
#include "key_walk.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// Input: a left press and a digit key.
ui::InputEvent click() {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = {10, 10};
    return e;
}

// Input events for the screen under test.
ui::InputEvent digit(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

// A made-up council with two candidates.
sim::CouncilView view() {
    sim::CouncilView v;
    v.candidate = {1, 2};
    v.candidate_votes = {5, 3};
    v.candidate_leader = {"A", "B"};
    v.human = 0;
    return v;
}

// The screen's callbacks, counting what it asked for.
struct Fixture {
    int calls = 0;
    int vote = -1;
    int answer = -1;
    std::shared_ptr<ui::CouncilArt> art = std::make_shared<ui::CouncilArt>();
    ui::CouncilScreen make(sim::CouncilOutcome outcome) {
        art->text.assign(0x1C - 0x0B + 1, "x");
        return ui::CouncilScreen(
            view(), art, [outcome](int) { return outcome; },
            [this](int v, int a) {
                ++calls;
                vote = v;
                answer = a;
                return ui::Transition::pop();
            });
    }
};

}  // namespace

TEST_CASE("council screen: a message goes on when the button is let go anywhere", "[ui][council]") {
    Fixture f;
    ui::ScreenStack stack;
    auto screen = std::make_unique<ui::CouncilScreen>(
        view(), f.art, [](int) { return sim::CouncilOutcome{}; }, [](int, int) { return ui::Transition::pop(); });
    const ui::CouncilScreen& shown = *screen;
    stack.reset(std::move(screen));
    stack.handle(click());
    CHECK(shown.state().stage == ui::CouncilStage::opening);
    ui::InputEvent up = click();
    up.type = ui::InputEvent::Type::mouse_up;
    stack.handle(up);
    CHECK(shown.state().stage == ui::CouncilStage::speech);
}

TEST_CASE("council screen: no result ends the meeting after the vote and one more click", "[ui][council]") {
    Fixture f;
    auto screen = f.make({});  // winner -1
    screen.set_remake(true);
    CHECK(screen.state().stage == ui::CouncilStage::opening);
    CHECK(screen.handle(click()).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().stage == ui::CouncilStage::speech);
    screen.handle(click());
    // The two candidates vote for themselves (or abstain) one after the other, the head line counts as they speak.
    CHECK(screen.state().stage == ui::CouncilStage::ai_vote);
    CHECK(screen.state().steps.size() == 2);
    screen.handle(click());
    screen.handle(click());
    CHECK(screen.state().stage == ui::CouncilStage::vote_menu);
    screen.handle(digit('3'));  // abstain
    CHECK(screen.state().stage == ui::CouncilStage::vote_cast);
    CHECK(screen.state().vote == 2);
    screen.handle(click());
    CHECK(screen.state().stage == ui::CouncilStage::no_result);
    CHECK(f.calls == 0);
    CHECK(screen.handle(click()).kind == ui::Transition::Kind::pop);
    CHECK(f.calls == 1);
    CHECK(f.vote == 2);
    CHECK(f.answer == 0);
}

TEST_CASE("council screen: a result asks for the answer; refusing is reported with the vote", "[ui][council]") {
    Fixture f;
    sim::CouncilOutcome win;
    win.winner = 1;
    auto screen = f.make(win);
    screen.set_remake(true);
    openmoo2::test::walk_held(screen);
    for (int i = 0; i < 4; ++i) {  // opening, statements, two votes
        screen.handle(click());
    }
    CHECK(screen.state().stage == ui::CouncilStage::vote_menu);
    screen.handle(digit('1'));  // the first candidate
    CHECK(screen.state().vote == 0);
    screen.handle(click());
    CHECK(screen.state().stage == ui::CouncilStage::result);
    screen.handle(click());
    CHECK(screen.state().stage == ui::CouncilStage::answer_menu);
    CHECK(f.calls == 0);
    screen.handle(digit('9'));  // not a row: nothing
    CHECK(screen.state().stage == ui::CouncilStage::answer_menu);
    CHECK(screen.handle(digit('2')).kind == ui::Transition::Kind::stay);  // refuse: the council's reply follows
    CHECK(screen.state().stage == ui::CouncilStage::refused);
    CHECK(f.calls == 0);
    CHECK(screen.handle(click()).kind == ui::Transition::Kind::pop);
    CHECK(f.calls == 1);
    CHECK(f.vote == 0);
    CHECK(f.answer == 1);
}

TEST_CASE("council screen: the menu rows name the candidates, the human is called by the 'you' text", "[ui][council]") {
    ui::CouncilArt art;
    art.text.assign(0x1C - 0x0B + 1, "t");
    art.text[ui::kJimYou - 0x0B] = "you";
    art.text[ui::kJimAbstain - 0x0B] = "abstain";
    sim::CouncilView v = view();
    v.candidate = {0, 2};
    const auto rows = ui::council_menu_rows(art, v, ui::CouncilStage::vote_menu);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0] == "you");
    CHECK(rows[1] == "  B");  // the leader name with two leading blanks
    CHECK(rows[2] == "abstain");
    CHECK(ui::council_menu_rows(art, v, ui::CouncilStage::answer_menu).size() == 2);
    CHECK(ui::council_menu_rows(art, v, ui::CouncilStage::opening).empty());
}

TEST_CASE("council screen: drawing without pictures or fonts does not fail", "[ui][council]") {
    ui::Surface surface;
    ui::draw_council(surface, ui::CouncilArt{}, view(), ui::CouncilState{});
    SUCCEED();
}

TEST_CASE("council screen: message placeholders are filled from the meeting (issue #209)", "[ui][council]") {
    ui::CouncilArt art;
    art.race_names = {"Ra", "Rb", "Rc"};
    sim::CouncilView v = view();
    v.candidate_race = {1, 2};
    v.human_race = 0;
    v.human_leader = "H";
    v.stardate_x10 = 35017;
    ui::CouncilTextArgs a;
    a.first = 2;
    a.second = 1;
    a.number = 7;
    // 0x82 number, 0x80 / 0x86 leader and race of the first empire, 0x84 / 0x87 of the second, 0x88 the year.
    CHECK(ui::fill_council_text(art, v, "\x82 v \x80 of \x86, \x84 \x87 in \x88.", a) ==
          "7 v B of Rc, A Rb in 3501.7.");
    art.decimal_comma = true;
    CHECK(ui::fill_council_text(art, v, "\x88", a) == "3501,7");
    a.first = 0;  // the human, who is no candidate
    CHECK(ui::fill_council_text(art, v, "\x80 \x86", a) == "H Ra");
}

namespace {

// A mouse event at a canvas position.
ui::InputEvent at(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    return e;
}

}  // namespace

TEST_CASE("council screen: Classic takes Enter for the messages and no key in a menu, the Remake every key",
          "[ui][council]") {
    ui::InputEvent enter = digit('1');
    enter.key = ui::Key::enter;
    enter.character = '\0';
    Fixture f;
    auto classic = f.make({});
    classic.handle(digit('b'));
    CHECK(classic.state().stage == ui::CouncilStage::opening);
    for (int i = 0; i < 4; ++i) {
        classic.handle(enter);
    }
    REQUIRE(classic.state().stage == ui::CouncilStage::vote_menu);
    classic.handle(enter);
    classic.handle(digit('1'));
    CHECK(classic.state().stage == ui::CouncilStage::vote_menu);

    auto remake = f.make({});
    remake.set_remake(true);
    for (int i = 0; i < 4; ++i) {
        remake.handle(digit('b'));
    }
    REQUIRE(remake.state().stage == ui::CouncilStage::vote_menu);
    remake.handle(enter);
    CHECK(remake.state().stage == ui::CouncilStage::vote_cast);
}

TEST_CASE("council screen: the click zones of the menus (verified against the original, 2026-12-18)", "[ui][council]") {
    Fixture f;
    sim::CouncilOutcome win;
    win.winner = 1;
    auto screen = f.make(win);
    for (int i = 0; i < 4; ++i) {
        screen.handle(click());
    }
    REQUIRE(screen.state().stage == ui::CouncilStage::vote_menu);
    using T = ui::InputEvent::Type;
    // The zones lie eight pixels below the rows' text: the second row answers from y 438 on.
    screen.handle(at(T::mouse_move, 250, 437));
    CHECK(screen.state().hover == 0);
    screen.handle(at(T::mouse_move, 250, 438));
    CHECK(screen.state().hover == 1);
    // A pointer outside every zone keeps the highlighted row; so does a click there (it does nothing).
    screen.handle(at(T::mouse_move, 600, 300));
    screen.handle(at(T::mouse_move, 216, 448));  // x 216 lies left of the zones
    CHECK(screen.state().hover == 1);
    screen.handle(at(T::mouse_down, 600, 300));
    CHECK(screen.state().stage == ui::CouncilStage::vote_menu);
    screen.handle(at(T::mouse_move, 250, 470));  // the third row
    CHECK(screen.state().hover == 2);
    screen.handle(at(T::mouse_down, 250, 425));  // inside the first row's zone
    CHECK(screen.state().stage == ui::CouncilStage::vote_cast);
    CHECK(screen.state().vote == 0);
    screen.handle(click());
    screen.handle(click());
    REQUIRE(screen.state().stage == ui::CouncilStage::answer_menu);
    CHECK(screen.state().hover == -1);           // a new menu starts at its first row
    screen.handle(at(T::mouse_move, 250, 470));  // the empty third row of the answer menu has no zone
    CHECK(screen.state().hover == -1);
    screen.handle(at(T::mouse_down, 250, 448));  // the second row: refuse
    CHECK(screen.state().stage == ui::CouncilStage::refused);
}

TEST_CASE("council screen: in the Remake the menu rows answer on their text", "[ui][council]") {
    Fixture f;
    sim::CouncilOutcome win;
    win.winner = 1;
    auto screen = f.make(win);
    screen.set_remake(true);
    for (int i = 0; i < 4; ++i) {
        screen.handle(click());
    }
    REQUIRE(screen.state().stage == ui::CouncilStage::vote_menu);
    using T = ui::InputEvent::Type;
    // The rows' texts start at y 409, 430 and 451, x 214.
    screen.handle(at(T::mouse_move, 214, 430));
    CHECK(screen.state().hover == 1);
    screen.handle(at(T::mouse_move, 250, 451));
    CHECK(screen.state().hover == 2);
    screen.handle(at(T::mouse_move, 250, 400));  // the head line above the rows
    CHECK(screen.state().hover == 2);
    screen.handle(at(T::mouse_down, 250, 409));
    CHECK(screen.state().stage == ui::CouncilStage::vote_cast);
    CHECK(screen.state().vote == 0);
}

TEST_CASE("council screen: the refusal reply's second sentence names the other candidate", "[ui][council]") {
    ui::CouncilArt art;
    art.text.assign(0x1C - 0x0B + 1, "");
    art.text[ui::kJimRefused - 0x0B] = "So be it.";
    art.text[ui::kJimRefusedHuman - 0x0B] = " \x80 rules.";
    sim::CouncilView v = view();
    v.candidate = {0, 2};
    v.candidate_leader = {"A", "B"};
    v.human = 0;
    // The reply is the first sentence, plus the second one with the other candidate's name when the human was elected.
    ui::CouncilTextArgs a;
    a.first = 2;
    CHECK(ui::fill_council_text(art, v, art.message(ui::kJimRefused) + art.message(ui::kJimRefusedHuman), a) ==
          "So be it. B rules.");
}

TEST_CASE("council screen: an accepted ruling of the elected human starts the ceremony, a click for each figure",
          "[ui][council]") {
    Fixture f;
    sim::CouncilOutcome win;
    win.winner = 0;  // the human (empire 0 in view())
    win.ceremony = {4, 9, 0};
    (void)f.make(win);  // sets up the texts of the art
    f.art->ceremony_text.assign(ui::kCeremonyMessages, "c");
    // Two voters are seated: three figures speak (the other candidate and the two voters).
    auto v = view();
    v.voters.resize(2);
    ui::CouncilScreen with_voters(
        v, f.art, [win](int) { return win; },
        [&f](int vote, int answer) {
            ++f.calls;
            f.vote = vote;
            f.answer = answer;
            return ui::Transition::pop();
        });
    with_voters.set_remake(true);
    const std::size_t clicks = 2 + with_voters.state().steps.size();
    for (std::size_t i = 0; i < clicks; ++i) {
        with_voters.handle(click());
    }
    REQUIRE(with_voters.state().stage == ui::CouncilStage::vote_menu);
    with_voters.handle(digit('1'));
    with_voters.handle(click());
    with_voters.handle(click());
    REQUIRE(with_voters.state().stage == ui::CouncilStage::answer_menu);
    with_voters.handle(digit('1'));  // accept
    REQUIRE(with_voters.state().stage == ui::CouncilStage::ceremony);
    CHECK(f.calls == 0);
    CHECK(with_voters.state().ceremony_messages == std::vector<int>{4, 9, 0});  // the outcome's, drawn by the rules
    with_voters.handle(click());
    CHECK(with_voters.state().ceremony_step == 1);
    with_voters.handle(click());
    CHECK(with_voters.state().ceremony_step == 2);
    CHECK(f.calls == 0);
    CHECK(with_voters.state().stage == ui::CouncilStage::ceremony);  // the third figure speaks
    CHECK(with_voters.handle(click()).kind == ui::Transition::Kind::pop);
    CHECK(f.calls == 1);
    CHECK(f.answer == 0);
    CHECK(with_voters.state().ceremony_step == 2);  // no figure after the last one while the picture fades out (#617)
}

// Another computer waits for his vote: it hears of it when it is settled, not after the last figure has spoken.
TEST_CASE("council screen: the vote is told once, as soon as nothing changes it any more (#2388)", "[ui][council]") {
    const auto run = [](int winner, const std::string& keys) {
        Fixture f;
        sim::CouncilOutcome outcome;
        outcome.winner = winner;
        outcome.ceremony = {4, 9, 0};
        auto screen = f.make(outcome);
        f.art->ceremony_text.assign(ui::kCeremonyMessages, "c");
        screen.set_remake(true);
        std::vector<std::string> told;  // when: the stage that stood there, and what
        screen.set_settled([&](int vote, int answer) {
            told.push_back(std::format("{} {} {}", static_cast<int>(screen.state().stage), vote, answer));
        });
        std::size_t next = 0;
        for (int n = 0; n < 40 && f.calls == 0; ++n) {
            screen.handle(screen.reads_on() ? click() : digit(keys.at(next++)));
        }
        CHECK(f.calls == 1);  // the end comes as always
        return told;
    };
    const auto at = [](ui::CouncilStage stage) { return static_cast<int>(stage); };
    using Told = std::vector<std::string>;
    // He is elected and accepts: before the ceremony.
    CHECK(run(0, "11") == Told{std::format("{} 0 0", at(ui::CouncilStage::answer_menu))});
    CHECK(run(1, "22") == Told{std::format("{} 1 1", at(ui::CouncilStage::answer_menu))});
    // Nobody is elected: with his vote.
    CHECK(run(-1, "3") == Told{std::format("{} 2 0", at(ui::CouncilStage::vote_cast))});
}

TEST_CASE("council screen: without ceremony texts, or when another empire was elected, accepting ends the meeting",
          "[ui][council]") {
    Fixture f;
    sim::CouncilOutcome other;
    other.winner = 1;
    auto screen = f.make(other);
    screen.set_remake(true);
    f.art->ceremony_text.assign(ui::kCeremonyMessages, "c");
    for (int i = 0; i < 4; ++i) {
        screen.handle(click());
    }
    screen.handle(digit('2'));
    screen.handle(click());
    screen.handle(click());
    CHECK(screen.handle(digit('1')).kind == ui::Transition::Kind::pop);  // winner 1 is not the human (0)
    CHECK(f.calls == 1);
}

TEST_CASE("council screen: the animation runs one frame per two ticks of the 18.2 Hz clock", "[ui][council]") {
    Fixture f;
    sim::CouncilOutcome none;
    auto screen = f.make(none);
    const auto dummy = std::make_shared<const render::Sprite>();
    const std::vector<std::shared_ptr<const render::Sprite>> ten(10, dummy);
    f.art->chamber_frames = ten;
    f.art->speaking_frames[0] = ten;
    f.art->banner_frames = {ten, ten};
    // 60 screen ticks are one second: 9 steps (18.2 clock ticks, one picture per two).
    for (int i = 0; i < 60; ++i) {
        screen.tick();
    }
    CHECK(screen.state().chamber_frame == 1);  // the first picture shows frame 1, after 9 comes 1 again (never 0)
    CHECK(screen.state().head_frame[0] == 0);  // nobody speaks
    CHECK(screen.state().banner_frame[0] == 0);
    for (int i = 0; i < 53; ++i) {  // 113 screen ticks: 17 steps
        screen.tick();
    }
    CHECK(screen.state().chamber_frame == 9);
}

TEST_CASE("council screen: only the speaker's head and the voting candidate's banner move on", "[ui][council]") {
    ui::CouncilArt art;
    const auto dummy = std::make_shared<const render::Sprite>();
    const std::vector<std::shared_ptr<const render::Sprite>> ten(10, dummy);
    art.chamber_frames = ten;
    art.speaking_frames[1] = ten;
    art.speaking_frames[0] = ten;
    art.banner_frames = {ten, ten};
    sim::CouncilView v = view();
    ui::CouncilState state;
    state.stage = ui::CouncilStage::ai_vote;
    state.steps = {{1, 5, 1, 2}, {-1, 2, 1, 3}};  // a voter in seat 1, then the second candidate's own vote
    ui::animate_council(art, v, state);
    CHECK(state.head_frame[1] == 1);
    CHECK(state.head_frame[0] == 0);
    CHECK(state.banner_frame[0] == 0);
    CHECK(state.banner_frame[1] == 0);
    state.step = 1;
    ui::animate_council(art, v, state);
    CHECK(state.head_frame[1] == 1);    // it keeps its frame
    CHECK(state.banner_frame[1] == 1);  // candidate empire 2 is on the second side
    CHECK(state.banner_frame[0] == 0);
    state.stage = ui::CouncilStage::vote_menu;  // the human (empire 0) is no candidate here: nothing moves
    ui::animate_council(art, v, state);
    CHECK(state.banner_frame[1] == 1);
    v.candidate = {0, 2};
    ui::animate_council(art, v, state);
    CHECK(state.banner_frame[0] == 1);  // the human's menu moves his banner
    CHECK(state.chamber_frame == 5);
    state.stage = ui::CouncilStage::vote_cast;
    ui::animate_council(art, v, state);
    CHECK(state.banner_frame[0] == 2);  // it goes on until the count
    state.stage = ui::CouncilStage::no_result;
    ui::animate_council(art, v, state);
    CHECK(state.banner_frame[0] == 2);
}

TEST_CASE("council screen: a human voter's own head speaks from his menu until the count", "[ui][council]") {
    ui::CouncilArt art;
    const std::vector<std::shared_ptr<const render::Sprite>> ten(10, std::make_shared<const render::Sprite>());
    art.speaking_frames[0] = ten;
    art.speaking_frames[1] = ten;
    art.banner_frames = {ten, ten};
    sim::CouncilView v = view();
    v.candidate = {4, 2};
    v.voters.resize(2);
    v.voters[0].empire = 5;
    v.voters[1].empire = v.human;
    ui::CouncilState state;
    for (const auto stage : {ui::CouncilStage::vote_menu, ui::CouncilStage::vote_cast}) {
        state.stage = stage;
        ui::animate_council(art, v, state);
    }
    CHECK(state.head_frame[1] == 2);
    CHECK(state.head_frame[0] == 0);
    CHECK(state.banner_frame == std::array<std::size_t, 2>{});
    state.stage = ui::CouncilStage::result;
    ui::animate_council(art, v, state);
    CHECK(state.head_frame[1] == 2);
}

TEST_CASE("council screen: a frame of the chamber lies on frame 0 alone", "[ui][council]") {
    const auto dot = [](std::int32_t x, std::uint8_t colour) {
        render::Sprite s;
        s.size = {8, 1};
        s.coding = render::Sprite::Coding::raw;
        s.bytes.assign(8, 0);
        s.bytes[static_cast<std::size_t>(x)] = colour;
        return std::make_shared<const render::Sprite>(std::move(s));
    };
    ui::CouncilArt art;
    art.chamber = dot(0, 5);
    art.chamber_frames = {art.chamber, dot(1, 6), dot(2, 7)};
    ui::CouncilState state;
    state.chamber_frame = 2;
    ui::Surface surface;
    ui::draw_council(surface, art, view(), state);
    CHECK(surface.pixels().at({0, 0}) == 5);
    CHECK(surface.pixels().at({1, 0}) == 0);  // not frame 1 as well
    CHECK(surface.pixels().at({2, 0}) == 7);
    state.still = true;
    ui::draw_council(surface, art, view(), state);
    CHECK(surface.pixels().at({2, 0}) == 0);  // animations off: frame 0
}

TEST_CASE("council screen: with the animations off the chamber stays, the speaker's head still moves",
          "[ui][council][settings-switches]") {
    ui::CouncilArt art;
    const std::vector<std::shared_ptr<const render::Sprite>> ten(10, std::make_shared<const render::Sprite>());
    art.chamber_frames = ten;
    art.speaking_frames[1] = ten;
    ui::CouncilState state;
    state.still = true;
    state.stage = ui::CouncilStage::ai_vote;
    state.steps = {{1, 5, 1, 2}};
    ui::animate_council(art, view(), state);
    CHECK(state.chamber_frame == 1);
    CHECK(state.head_frame[1] == 1);
}

TEST_CASE("council screen: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][council][speed]") {
    speed_test::check_screen_speed([] {
        auto art = std::make_shared<ui::CouncilArt>();
        art->text.assign(0x1C - 0x0B + 1, "x");
        return std::make_unique<ui::CouncilScreen>(
            view(), art, [](int) { return sim::CouncilOutcome{}; }, [](int, int) { return ui::Transition::pop(); });
    });
}

TEST_CASE("council screen with keys: the light begins on the row that binds to nothing; Classic has none (#1970)",
          "[ui][council][mark]") {
    using ui::Key;
    // Every vote: the row of the ruling must not be that of the vote.
    for (const auto& [classic, vote] :
         {std::pair{false, 0}, std::pair{false, 1}, std::pair{false, 2}, std::pair{true, 0}}) {
        CAPTURE(classic, vote);
        Fixture f;
        sim::CouncilOutcome win;
        win.winner = 1;
        f.art->text.assign(0x1C - 0x0B + 1, "x");
        auto made = std::make_unique<ui::CouncilScreen>(
            view(), f.art, [win](int) { return win; }, [](int, int) { return ui::Transition::pop(); });
        made->set_remake(!classic);
        const auto& s = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        for (int i = 0; i < 8 && s.state().stage != ui::CouncilStage::vote_menu; ++i) {
            walk.press({Key::enter});
        }
        REQUIRE(s.state().stage == ui::CouncilStage::vote_menu);
        if (classic) {
            walk.press({Key::down, Key::up, Key::tab, Key::space});
            CHECK(s.state().stage == ui::CouncilStage::vote_menu);
            CHECK(s.state().hover == -1);
            CHECK_FALSE(walk.stack.marked_place());
            continue;
        }
        CHECK(s.state().hover == 2);
        for (int row = 2; row > vote; --row) {
            walk.press({Key::up});
            CHECK(s.state().hover == row - 1);
        }
        if (vote == 2) {
            walk.press({Key::up, Key::down});  // the first key moves at once here
        }
        walk.press({Key::enter});
        CHECK(s.state().stage == ui::CouncilStage::vote_cast);
        CHECK(s.state().vote == vote);
        walk.press({Key::enter, Key::enter});
        REQUIRE(s.state().stage == ui::CouncilStage::answer_menu);
        walk.wait(ui::kMarkRestTicks);
        CHECK(s.state().hover == 1);  // the refusal
        walk.press({Key::enter});
        CHECK(s.state().stage == ui::CouncilStage::refused);
    }
}
