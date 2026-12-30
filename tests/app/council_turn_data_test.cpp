// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test of a council that meets after the player's battles in the same turn (#481). Owner's PC only. Runs
// when MOO2_LBX_DIR names the data folder and OPENMOO2_COUNCIL_TURN_CASES a local text file with one turn per line:
//
//   <save.GAM> <x>,<y> <x>,<y> ...        (the save absolute or relative to the case file; the clicks in the battle
//   step)
//
// The turn is ended with the TURN button on the screens of the program: what the council screen shows must be what the
// game holds afterwards.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr std::size_t kLastVote = 0xE71;
constexpr int kNobody = 0xFF;

// One turn of the case file.
struct Case {
    fs::path save;
    std::vector<render::Point> clicks;
};

std::vector<Case> read_cases(const fs::path& file) {
    std::ifstream in(file);
    REQUIRE(in);
    std::vector<Case> out;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string save;
        if (!(words >> save) || save[0] == '#') {
            continue;
        }
        Case c{file.parent_path() / content::from_utf8(save), {}};
        char comma = 0;
        for (render::Point p; words >> p.x >> comma >> p.y;) {
            c.clicks.push_back(p);
        }
        out.push_back(std::move(c));
    }
    return out;
}

// The parts of the running program; the session outlives the screens.
struct Game {
    app::Options options;
    app::Session session;
    ui::ScreenStack stack;

    void click(render::Point at) {
        ui::InputEvent e;
        e.pos = at;
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack.handle(e);
        }
    }
    void run(int ticks) {
        for (int n = 0; n < ticks && !stack.finished(); ++n) {
            stack.tick();
        }
    }
    [[nodiscard]] std::string shown() { return std::string{stack.top()->name()}; }
};

// Opens a save on the galaxy map.
void open(Game& g, const fs::path& save, const std::string& data, save::SidecarMode mode,
          const std::shared_ptr<const content::GameRules>& rules) {
    g.options.load = content::to_utf8(save);
    g.options.data_dir = data;
    g.session.rules = rules;
    g.session.game_mode = mode;
    g.session.program_mode = mode;
    g.session.comforts = mode == save::SidecarMode::classic ? ComfortFeatures::none() : ComfortFeatures{};
    g.session.comforts.turn_warning = false;
    auto map = app::open_galaxy_map(g.options, g.session);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map);
    g.stack.push(std::move(*map));
    g.run(5);
}

// Ends the turn and plays its battles, up to the council. Returns whether a tactical battle was fought.
bool to_council(Game& g, const std::vector<render::Point>& clicks) {
    bool battle = false;
    int fought = 0;  // looks at the battle, 60 ticks apart
    g.click({578, 453});
    std::size_t next = 0;
    for (int n = 0; n < 400 && g.shown() != "council"; ++n) {
        g.run(60);
        if (g.shown() == "tactical") {
            battle = true;
            if (fought++ % 60 == 2) {
                g.click({300, 373});  // AUTO; again only when the battle has not ended for long
            }
        } else if (g.shown() == "ground-combat" || g.shown() == "science") {
            g.click({320, 240});
        } else if (g.shown() != "council" && g.shown() != "turn-battles" && next < clicks.size()) {
            g.click(clicks[next++]);
        }
    }
    INFO("shown: " << g.shown() << ", clicks used " << next);
    REQUIRE(g.shown() == "council");
    return battle;
}

int closed_before_the_turn_was_through = 0;

// Goes through the meeting with a vote for `row`; refuses a ruling. Returns what the screen showed at the count.
ui::CouncilState vote(Game& g, int row) {
    std::optional<ui::CouncilState> seen;
    for (int n = 0; n < 40 && g.shown() == "council"; ++n) {
        const auto& state = dynamic_cast<const ui::CouncilScreen&>(*g.stack.top()).state();
        if (state.stage == ui::CouncilStage::vote_menu) {
            g.click({253, 420 + 21 * row});  // in the zones of both modes
            seen = state;
        } else if (state.stage == ui::CouncilStage::answer_menu) {
            g.click({253, 441});
        } else {
            g.click({320, 300});
        }
    }
    if (g.shown() == "turn-battles") {
        // Until the turn is through nothing is painted: what the meeting has left is no picture (#2472).
        CHECK(g.stack.top()->shows_nothing() == g.session.program_is_remake());
        ++closed_before_the_turn_was_through;
    }
    REQUIRE(seen);
    REQUIRE(g.shown() != "council");
    g.run(5);
    return *seen;
}

// Every shown vote is the one the game holds after the turn.
void check_votes(const app::Session& s, const ui::CouncilState& seen) {
    int candidate[2] = {-1, -1};
    REQUIRE_FALSE(seen.steps.empty());
    for (const ui::CouncilVoteStep& step : seen.steps) {
        const int held = s.save->players[static_cast<std::size_t>(step.empire)].raw[kLastVote];
        INFO("empire " << step.empire << " was shown voting " << step.choice << ", the game holds " << held);
        if (step.choice == 0) {
            CHECK(held == kNobody);
            continue;
        }
        int& of = candidate[step.choice - 1];
        CHECK(held != kNobody);
        CHECK((of < 0 || of == held));
        of = held;
    }
    CHECK((candidate[0] < 0 || candidate[0] != candidate[1]));
}

}  // namespace

TEST_CASE("council in the turn: after the player's battles the screen shows the votes that count (#481)",
          "[app][turn][council][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string file = content::environment_variable("OPENMOO2_COUNCIL_TURN_CASES");
    if (dir.empty() || file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COUNCIL_TURN_CASES is not set");
    }
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded);
    const auto rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    bool battle = false;
    closed_before_the_turn_was_through = 0;
    for (const Case& c : read_cases(content::from_utf8(file))) {
        for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
            INFO(content::to_utf8(c.save) << (mode == save::SidecarMode::classic ? " Classic" : " Remake"));
            const fs::path root = test::unique_root("openmoo2-council-turn");
            fs::create_directories(root);
            auto g = std::make_unique<Game>();
            open(*g, c.save, dir, mode, rules);
            const auto before = g->session.save;
            battle = to_council(*g, c.clicks) || battle;
            // During the meeting the game is still the one before the turn; that is what closing the window saves.
            CHECK(g->session.save == before);
            g->session.save_dir = root;
            g->session.in_game = true;
            REQUIRE(app::write_auto_save(g->session).empty());
            const ui::CouncilState seen = vote(*g, 0);
            CHECK(g->session.save->header.stardate_x10 == before->header.stardate_x10 + 1);
            check_votes(g->session, seen);

            // Loaded again and played in the same way it is the same meeting and the same game.
            fs::path saved;
            for (const auto& entry : fs::directory_iterator(root)) {
                if (entry.path().stem() == "SAVE10") {
                    saved = entry.path();
                }
            }
            REQUIRE_FALSE(saved.empty());
            auto again = std::make_unique<Game>();
            open(*again, saved, dir, mode, rules);
            if (mode == save::SidecarMode::classic) {
                static_cast<void>(to_council(*again, c.clicks));
            } else {  // the Remake's save goes on at the meeting (#439)
                again->run(5);
                REQUIRE(again->shown() == "council");
            }
            const ui::CouncilState second = vote(*again, 0);
            CHECK(second.outcome.tally == seen.outcome.tally);
            CHECK(again->session.save->header.rng_seed == g->session.save->header.rng_seed);
            check_votes(again->session, second);

            // Another vote is another count, the votes of the others stay.
            auto other = std::make_unique<Game>();
            open(*other, c.save, dir, mode, rules);
            static_cast<void>(to_council(*other, c.clicks));
            const ui::CouncilState abstains = vote(*other, 2);
            check_votes(other->session, abstains);
            REQUIRE(abstains.steps.size() == seen.steps.size());
            for (std::size_t k = 0; k < seen.steps.size(); ++k) {
                CHECK(abstains.steps[k].choice == seen.steps[k].choice);
            }
            CHECK(other->session.save->players[other->session.viewer].raw[kLastVote] == kNobody);

            // Leaving the program at the council does not hang.
            auto left = std::make_unique<Game>();
            open(*left, c.save, dir, mode, rules);
            static_cast<void>(to_council(*left, c.clicks));
            left.reset();

            // The Remake's recording takes the turn as it was.
            if (g->session.replay.recording()) {
                auto player = app::ReplayPlayer::open(g->session);
                REQUIRE(player.has_value());
                CHECK((*player)->next_turn());
                CHECK((*player)->problem().empty());
                CHECK((*player)->session().save->header.rng_seed == g->session.save->header.rng_seed);
            } else {
                CHECK(mode == save::SidecarMode::classic);
            }
            fs::remove_all(root);
        }
    }
    CHECK(battle);
    CHECK(closed_before_the_turn_was_through > 0);
}
