// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question of a mod to the player in the program (#2845) without the player's data: the words of its box, the
// answer as an order with journal and recording, saves while it waits, undo, and everything that must not hold up a
// turn.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/home_star.hpp"
#include "../../src/app/src/mod_scripts.hpp"
#include "../../src/app/src/mod_windows.hpp"
#include "mod_script_game.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;
using namespace mod_script_game;

namespace {

// A mod that asks in every turn and counts the answers: 100 for "take", 1 for "leave", which a closed box means.
constexpr const char* kAsks = R"(
on('turn_start', function(e) act.ask(1, 'ask', { 'take', 'leave', closed = 'leave' }) end)
on('answered', function(e)
  act.add('count', e.answer == 'take' and 100 or 1)
  if e.answer == 'take' then act.give_money(e.who, 200) end
end))";

test::ModFiles asking(const std::string& script, const std::string& id) {
    test::ModFiles files = scripted(script, id);
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = R"({"title": "The \"Loan\"", "ask": "Do you take\n\n200 {money}?", "take": "Yes, 200 {money}",
"leave": "No"})";
        } else if (name == "text/de.json") {
            text =
                R"({"title": "Der Kredit", "ask": "Nimmst du 200 {money}?", "take": "Ja, 200 {money}", "leave": "Nein"})";
        }
    }
    return files;
}

// A game with this mod whose question waits for the player.
struct Asked : Game {
    explicit Asked(const std::string& name, const std::string& script = kAsks, bool replays = false) : Game(name) {
        session.comforts.replays = replays;
        add(asking(script, "test.script"), "test.script");
        (void)begin();
        REQUIRE(app::mod_asks(session));
    }
    // The question that waits, as an order that answers it.
    [[nodiscard]] sim::Command with(int answer) const {
        const auto all = app::mod_questions(session);
        REQUIRE(all.size() == 1);
        return {.player = session.viewer,
                .order = sim::AnswerMod{
                    .script = all[0].script, .answer = static_cast<std::uint8_t>(answer), .turn = all[0].turn}};
    }
    void answer(int n) {
        const sim::CommandResult result = app::issue_command(session, with(n));
        INFO(result.message);
        REQUIRE(result.ok());
    }
    void save_and_load(const std::string& slot = "SAVE3", int number = 3) {
        REQUIRE(app::save_to_slot(session, number, "asks").empty());
        auto map = app::load_into_session(options, session, app::game_save_path(session, session.save_dir, slot));
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
    }
};

}  // namespace

TEST_CASE("mod question in the program: the words of the box say who asks and what closing means",
          "[app][mods][script][ask]") {
    Asked g("openmoo2-mod-ask-words");
    const auto en = app::mod_question_text(g.session);
    REQUIRE(en);
    CHECK(en->title == "Mod \"The 'Loan'\"");  // the title is a stranger's
    CHECK(en->text == "Do you take  200 BC?");
    CHECK(en->closing == "(If you close this box, answer 2 counts.)");
    CHECK(en->answers == std::vector<std::string>{"Yes, 200 BC", "No"});
    CHECK(en->closed == 1);
    g.session.language = Language::german;  // in the language of now, whenever it was asked
    const auto de = app::mod_question_text(g.session);
    REQUIRE(de);
    CHECK(de->title == "Mod \"Der Kredit\"");
    CHECK(de->text == "Nimmst du 200 BC?");
    CHECK(de->closing == "(Schließt du dieses Fenster, zählt Antwort 2.)");
    CHECK(de->answers == std::vector<std::string>{"Ja, 200 BC", "Nein"});
    // With one answer there is nothing to say about closing.
    Asked one("openmoo2-mod-ask-one",
              "on('turn_start', function() act.ask(1, 'ask', { 'take', closed = 'take' }) end)");
    CHECK(app::mod_question_text(one.session)->text == "Do you take  200 BC?");
    CHECK(app::mod_question_text(one.session)->closing.empty());
}

TEST_CASE("mod question in the program: the answer is an order that leaves the game as it is",
          "[app][mods][script][ask]") {
    Asked g("openmoo2-mod-ask-order");
    const auto game = g.session.save;
    const save::Bytes before = g.bytes();
    const std::size_t journal = g.session.journal.size();
    const sim::Command take = g.with(0);
    g.answer(0);
    CHECK(g.session.save == game);
    CHECK(g.bytes() == before);
    REQUIRE(g.session.journal.size() == journal + 1);
    CHECK(g.session.journal.back().ends_with("mod-answer 0 0 1 0"));
    CHECK_FALSE(app::mod_asks(g.session));
    CHECK(app::mod_questions(g.session).size() == 1);       // it is there until the end of the turn
    CHECK_FALSE(app::issue_command(g.session, take).ok());  // once is enough
    CHECK(g.session.journal.size() == journal + 1);
    const std::int64_t money = g.money();
    Game plain("openmoo2-mod-ask-order-plain");
    plain.turn();
    g.turn();
    CHECK(g.count() == 100);
    CHECK(g.money() == money + 200 + plain.money() - Game("openmoo2-mod-ask-order-start").money());
    // The next question is another one: the order of before does not answer it.
    REQUIRE(app::mod_asks(g.session));
    const sim::CommandResult late = app::issue_command(g.session, take);
    CHECK(late.refusal == sim::CommandRefusal::not_possible);
    CHECK(app::mod_asks(g.session));
}

TEST_CASE("mod question in the program: an order that no question waits for is refused",
          "[app][mods][script][ask][security]") {
    Asked g("openmoo2-mod-ask-refused");
    const auto scripts = g.session.mod_scripts;
    const std::size_t journal = g.session.journal.size();
    for (const std::string text :
         {"mod-answer 0 0 1 2", "mod-answer 0 0 1 255", "mod-answer 0 1 1 0", "mod-answer 0 255 1 0",
          "mod-answer 0 0 0 0", "mod-answer 0 0 2 0", "mod-answer 1 0 1 0", "mod-answer 12 0 1 0"}) {
        INFO(text);
        const auto order = sim::parse_command(text);
        REQUIRE(order.has_value());
        CHECK(sim::to_text(*order) == text);
        CHECK_FALSE(app::issue_command(g.session, *order).ok());
    }
    for (const std::string text :
         {"mod-answer", "mod-answer 200 0 1 0", "mod-answer 0 0 1", "mod-answer 0 0 1 0 0", "mod-answer 0 256 1 0",
          "mod-answer 0 0 1000000001 0", "mod-answer 0 0 1 x", "mod-answer 0 0 1 -1"}) {
        INFO(text);
        CHECK_FALSE(sim::parse_command(text).has_value());
    }
    CHECK(g.session.mod_scripts == scripts);
    CHECK(g.session.journal.size() == journal);
}

// The network's turn that runs out, a run of turns, the command line: whoever ends the turn does not wait for an
// answer.
TEST_CASE("mod question in the program: a turn ends without an answer", "[app][mods][script][ask]") {
    Asked g("openmoo2-mod-ask-none");
    for (int n = 1; n <= 3; ++n) {
        g.turn();
        CHECK(g.count() == n);
        CHECK(app::mod_asks(g.session));
    }
    // But nobody passes over it by himself: a run of turns stops there, and the log of messages has it.
    const app::CollectedTurn turn = app::collect_turn_events(g.session);
    const auto asks = std::ranges::find_if(
        turn.events, [](const auto& e) { return e.event.text.find("asks you something") != std::string::npos; });
    REQUIRE(asks != turn.events.end());
    CHECK(asks->cause == app::StopCause::question);
    CHECK(app::waiting_windows(g.session));
    g.answer(1);
    CHECK_FALSE(app::waiting_windows(g.session));
}

TEST_CASE("mod question in the program: saved while it waits, it is asked again, and the answer stays",
          "[app][mods][script][ask][saves]") {
    const auto play = [](const std::string& name, bool saved, int answer) {
        Asked g(name);
        g.save_and_load("SAVE2", 2);  // as every game a player goes on with
        for (int n = 0; n < 3; ++n) {
            if (saved) {
                g.save_and_load();
                REQUIRE(app::mod_asks(g.session));
                CHECK(app::mod_question_text(g.session)->answers.size() == 2);
            }
            g.answer(answer);
            if (saved) {
                CHECK_FALSE(app::nothing_played(g.session));  // closing the program must not lose it
                g.save_and_load();
                CHECK_FALSE(app::mod_asks(g.session));
            }
            g.turn();
        }
        return std::pair{g.bytes(), mods::script_lines(*g.session.mod_scripts)};
    };
    for (const int answer : {0, 1}) {
        INFO("answer " << answer);
        CHECK(play("openmoo2-mod-ask-saved", true, answer) == play("openmoo2-mod-ask-whole", false, answer));
    }
}

// A new game tells its first messages in a way of its own, before the name of the home star is asked.
TEST_CASE("mod question in the program: a question of the first turn comes before the home star is named",
          "[app][mods][script][ask]") {
    Asked g("openmoo2-mod-ask-first");
    auto built = app::build_galaxy_map(g.session, "first");
    REQUIRE(built.has_value());
    auto& map = dynamic_cast<ui::GalaxyMapScreen&>(**built);
    int named = 0;
    const auto name = [&named](ui::GalaxyMapScreen&) { ++named; };
    g.session.pending_reports.clear();
    app::ask_behind_reports(g.session, map, name);
    CHECK(named == 0);
    CHECK(map.has_start_prompt());
    g.answer(0);
    app::ask_behind_reports(g.session, map, name);
    CHECK(named == 1);
}

TEST_CASE("mod question in the program: the recording has the answers and plays the same game",
          "[app][mods][script][ask][saves]") {
    Asked g("openmoo2-mod-ask-replay", kAsks, true);
    for (int n = 0; n < 4; ++n) {
        if (n != 2) {
            g.answer(n == 3 ? 1 : 0);
        }
        const auto tax = app::issue_command(
            g.session,
            {.player = 0, .order = sim::SetTaxRate{.percent = static_cast<std::uint8_t>(n % 2 == 0 ? 20 : 0)}});
        REQUIRE(tax.ok());
        g.turn();
    }
    const app::ReplayBytes image = app::replay_image(*g.session.save);
    auto player = app::ReplayPlayer::open(g.session);
    INFO((player ? std::string{} : player.error()));
    REQUIRE(player.has_value());
    while ((*player)->step()) {
    }
    INFO((*player)->problem());
    CHECK((*player)->problem().empty());
    CHECK((*player)->at_end());
    CHECK(app::replay_image(*(*player)->session().save) == image);
}

TEST_CASE("mod question in the program: the answer cannot be taken back, what comes after it can",
          "[app][mods][script][ask][undo]") {
    Asked g("openmoo2-mod-ask-undo");
    g.session.comforts.undo_orders = true;
    const auto tax = [&g](int percent) {
        REQUIRE(app::issue_command(
                    g.session, {.player = 0, .order = sim::SetTaxRate{.percent = static_cast<std::uint8_t>(percent)}})
                    .ok());
        g.session.undo.observe(g.session);
    };
    g.session.undo.observe(g.session);
    tax(20);
    REQUIRE(g.session.undo.size() == 1);
    g.answer(0);
    g.session.undo.observe(g.session);
    CHECK(g.session.undo.size() == 0);
    CHECK(g.session.undo.end() == app::UndoEnd::choice);
    CHECK_FALSE(g.session.undo.take_back(g.session));
    const std::size_t journal = g.session.journal.size();
    tax(40);
    REQUIRE(g.session.undo.take_back(g.session) == app::UndoWhat::tax);
    CHECK(g.session.journal.size() == journal);
    CHECK_FALSE(app::mod_asks(g.session));  // the answer stands
    g.turn();
    CHECK(g.count() == 100);
}

TEST_CASE("mod question in the program: nobody is asked where the scripts do not run",
          "[app][mods][script][ask][security][classic]") {
    Asked g("openmoo2-mod-ask-closed");
    const sim::Command take = g.with(0);
    const auto closed = [&g, &take] {
        return !app::mod_asks(g.session) && !app::mod_question_text(g.session) &&
               app::mod_question_box(g.session).kind == ui::Transition::Kind::stay &&
               !app::waiting_windows(g.session) && !app::issue_command(g.session, take).ok();
    };
    SECTION("the scripts are not allowed") {
        g.session.scripts_allowed.clear();
        CHECK(closed());
    }
    SECTION("Classic") {
        g.session.program_mode = save::SidecarMode::classic;
        CHECK(closed());
    }
    SECTION("a campaign") {
        g.session.campaign = std::make_shared<app::CampaignGame>();
        CHECK(closed());
        g.session.campaign.reset();
    }
    SECTION("the player has ended the script") {
        app::end_mod_script(g.session, 0);
        CHECK(closed());
        g.turn();
        CHECK(g.count() == 0);
    }
    SECTION("the question is for somebody else") {  // of several people at one computer, once they have scripts (#2803)
        g.session.viewer = 1;
        CHECK_FALSE(app::mod_asks(g.session));
        CHECK_FALSE(app::mod_question_text(g.session));
        g.session.viewer = 0;
        CHECK(app::mod_asks(g.session));
    }
}

// The box is made of the game's pictures. Without them the answer that the author named counts at once: no box that
// nobody sees, and no question that comes again and again.
TEST_CASE("mod question in the program: the box gives one answer, whatever happens", "[app][mods][script][ask]") {
    Asked g("openmoo2-mod-ask-box");
    ui::Transition shown = app::mod_question_box(g.session);
    if (shown.kind == ui::Transition::Kind::stay) {
        CHECK_FALSE(app::mod_asks(g.session));
        g.turn();
        CHECK(g.count() == 1);
        return;
    }
    auto* box = dynamic_cast<ui::ChoiceBoxScreen*>(shown.next.get());
    REQUIRE(box != nullptr);
    CHECK(box->options().size() == 2);
    // Another game behind the open box: its answer finds nothing, and the question of now is over all the same.
    for (int n = 0; n < 60; ++n) {
        (void)box->tick();
    }
    auto other = std::make_shared<mods::GameScripts>(*g.session.mod_scripts);
    (*other)[0].asked->turn = 7;
    g.session.mod_scripts = std::move(other);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(box->handle(escape).kind == ui::Transition::Kind::pop);
    CHECK_FALSE(app::mod_asks(g.session));
    CHECK(g.session.mod_scripts->front().asked->given == std::uint8_t{1});
}
