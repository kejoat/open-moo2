// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several mods with scripts in one running game, one of them with everything there is: a question, a page, panels and
// what happens (#2802, #2804, #2845, #2846). Without the player's data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/mod_panels.hpp"
#include "../../src/app/src/mod_windows.hpp"
#include "../mods/everything_mod.hpp"
#include "mod_script_game.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/save/remake_save.hpp"

using namespace openmoo2;
using namespace mod_script_game;

namespace {

// A screen with a name of the game's: the panels ask for nothing else.
class Named final : public ui::Screen {
public:
    explicit Named(std::string name) : name_(std::move(name)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::string name_;
};

std::int64_t value(const Game& g, std::string_view id, std::size_t script = 0) {
    const mods::GameScript& one = g.session.mod_scripts->at(script);
    const auto at = std::ranges::find(one.mod->variables, id, &mods::ScriptVariable::id);
    REQUIRE(at != one.mod->variables.end());
    return one.values.at(static_cast<std::size_t>(at - one.mod->variables.begin()));
}

// Three mods: everything, one that only asks, one that only counts.
void begin(Game& g) {
    g.add(test::everything_mod(), "test.all");
    test::ModFiles asks = scripted(
        "on('turn_start', function(e) act.ask(1, 'hello', { 'hello', 'title', closed = 'title' }) end)\n"
        "on('answered', function(e) act.add('count', e.answer == 'hello' and 10 or 1) end)",
        "test.asks");
    g.add(asks, "test.asks");
    g.add("on('turn_end', function() act.add('count', 1) end)", "test.counts");
    (void)g.begin();
    REQUIRE(g.session.mod_scripts->size() == 3);
}

// Answers every question that waits: of the mods in turn the first one, the second one, or none at all.
void answer(Game& g, int turn) {
    const auto all = app::mod_questions(g.session);
    CHECK(all.size() == 2);
    for (const sim::ModQuestion& q : all) {
        const int n = (turn + static_cast<int>(q.script)) % 3;
        if (n == 2) {
            continue;
        }
        const sim::CommandResult result = app::issue_command(
            g.session,
            {.player = g.session.viewer,
             .order = sim::AnswerMod{.script = q.script, .answer = static_cast<std::uint8_t>(n), .turn = q.turn}});
        INFO(result.message);
        REQUIRE(result.ok());
    }
}

void reload(Game& g) {
    REQUIRE(app::save_to_slot(g.session, 3, "piece").empty());
    auto map =
        app::load_into_session(g.options, g.session, app::game_save_path(g.session, g.session.save_dir, "SAVE3"));
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
}

// A technology that comes between two turns, as by an order of the player.
void learn(Game& g, int n) {
    auto state = save::to_turn_state(*g.session.save, "learn");
    REQUIRE(state.has_value());
    constexpr int kTechnology = 0x117, kKnown = 3;
    state->players.w8(1, kTechnology + n, kKnown);
    save::SaveFile game = *g.session.save;
    REQUIRE_FALSE(save::apply_turn_state(game, *state, "learn"));
    g.session.save = std::make_shared<const save::SaveFile>(std::move(game));
}

// Looks at the page and at the panel beside the map, and gives their words.
std::string looked_at(Game& g) {
    std::string out;
    const ui::ModPage page = app::mod_page(g.session, 0);
    for (const ui::ModPagePart& part : page.parts) {
        out += part.text + "|";
    }
    ui::ScreenStack stack;
    app::PanelsBeside beside(g.session, stack);
    stack.push(std::make_unique<Named>("galaxy-map"));
    auto assets = std::exchange(g.session.assets, nullptr);  // the pictures of the panel are not needed here
    beside.panels().set_art(std::make_shared<const ui::MetalArt>());
    beside.look({1280, 540}, 1);
    beside.fill();
    ui::Surface surface;
    beside.panels().draw_over_picture(surface);
    render::Rgba32Image stage{{1280, 540}, std::vector<std::uint8_t>(std::size_t{1280} * 540 * 4)};
    beside.panels().draw_strip(stage, 10);
    for (const ui::ModPanelBlock& block : beside.panels().blocks()) {
        for (const ui::ModPanelBlock::Line& line : block.lines) {
            for (const ui::ModPageRow::Piece& piece : line.row.pieces) {
                out += piece.text + "/";
            }
        }
    }
    g.session.assets = std::move(assets);
    return out;
}

}  // namespace

TEST_CASE("mods together: one game with a question, a page, a panel and what happens, whole and in pieces",
          "[app][mods][script][ask][window][panel][saves]") {
    constexpr int kTurns = 12;
    Game whole("openmoo2-mods-together"), pieces("openmoo2-mods-together-pieces");
    for (Game* g : {&whole, &pieces}) {
        begin(*g);
        g->session.in_game = true;
        app::switch_panel(g->session, *g->session.mod_scripts->front().mod, 0, true);
        reload(*g);  // as every game a player goes on with
    }
    for (int turn = 1; turn <= kTurns; ++turn) {
        INFO("turn " << turn);
        reload(pieces);
        REQUIRE(app::mod_asks(pieces.session));
        for (Game* g : {&whole, &pieces}) {
            answer(*g, turn);
            if (turn % 4 == 0) {
                learn(*g, 100 + turn);
            }
        }
        reload(pieces);
        // Looking at it changes nothing: only one of the two does it.
        const std::string seen = looked_at(pieces);
        CHECK(seen.find(std::format("Taken {} times", value(pieces, "taken"))) != std::string::npos);
        whole.turn();
        pieces.turn();
        REQUIRE(whole.bytes() == pieces.bytes());
        REQUIRE(mods::script_lines(*whole.session.mod_scripts) == mods::script_lines(*pieces.session.mod_scripts));
        for (const mods::GameScript& one : *whole.session.mod_scripts) {
            REQUIRE(one.runs());
        }
        CHECK(value(whole, "count", 2) == turn);
        CHECK(value(whole, "taken") + value(whole, "left") == turn);
        whole.session.pending_reports.clear();
        pieces.session.pending_reports.clear();
    }
    CHECK(value(whole, "taken") == kTurns / 3);
    CHECK(value(whole, "known") >= 3);
    CHECK(value(whole, "untold") == 0);
}

// The recording has the answers, and whoever plays it gets the same game with the same dice.
TEST_CASE("mods together: the recording plays the same game", "[app][mods][script][ask][saves]") {
    Game g("openmoo2-mods-together-replay");
    g.session.comforts.replays = true;
    begin(g);
    for (int turn = 1; turn <= 5; ++turn) {
        answer(g, turn);
        g.turn();
    }
    REQUIRE(value(g, "taken") >= 1);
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

// Classic has none of it, whatever the session still holds.
TEST_CASE("mods together: nothing of them in Classic", "[app][mods][script][classic]") {
    Game g("openmoo2-mods-together-classic");
    begin(g);
    g.session.in_game = true;
    app::switch_panel(g.session, *g.session.mod_scripts->front().mod, 0, true);
    REQUIRE(app::mod_asks(g.session));
    REQUIRE(app::mod_windows_open(g.session));
    REQUIRE(app::game_has_panels(g.session));
    const auto before = mods::script_lines(*g.session.mod_scripts);
    g.session.game_mode = save::SidecarMode::classic;
    g.session.program_mode = save::SidecarMode::classic;
    CHECK_FALSE(app::mod_asks(g.session));
    CHECK_FALSE(app::mod_windows_open(g.session));
    CHECK_FALSE(app::game_has_panels(g.session));
    CHECK_FALSE(app::has_mod_page(g.session, 0));
    CHECK(mods::script_lines(*g.session.mod_scripts) == before);
}
