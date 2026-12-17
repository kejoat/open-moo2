// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The council screen's stages without game data (issue #207, docs/re/council-screens.md): the opening and the speech
// need a click, the vote and the answer need a choice, a count without a result ends the meeting.
#include "openmoo2/ui/council_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

ui::InputEvent click() {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = {10, 10};
    return e;
}

ui::InputEvent digit(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

sim::CouncilView view() {
    sim::CouncilView v;
    v.candidate = {1, 2};
    v.candidate_votes = {5, 3};
    v.candidate_leader = {"A", "B"};
    v.human = 0;
    return v;
}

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

TEST_CASE("council screen: no result ends the meeting after the vote and one more click", "[ui][council]") {
    Fixture f;
    auto screen = f.make({});  // winner -1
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
    CHECK(screen.handle(digit('2')).kind == ui::Transition::Kind::pop);  // refuse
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
