// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The order of the screens at the end of a game with the player's own data (docs/re/hall-of-fame.md section 1). Needs
// MOO2_LBX_DIR, the data folder; no saves and no captures.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hall_store.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/ui/screen_chain.hpp"
#include "openmoo2/ui/video.hpp"

using namespace openmoo2;

namespace {

// Closes one screen after the other with Enter and notes what came: a clip's name, "score", "hall-of-fame".
// `look`: called with every one while it is there.
std::vector<std::string> run_to_the_end(app::Session& session,
                                        const std::function<void(const std::string&)>& look = {}) {
    bool finished = false;
    session.in_game = true;
    auto flow = app::open_end_of_game(session, [&finished] {
        finished = true;
        return ui::Transition::pop();
    });
    INFO((flow ? std::string{} : flow.error()));
    REQUIRE(flow.has_value());
    CHECK_FALSE(session.in_game);  // from its first film on nothing saves the finished game (#1130)
    auto* chain = dynamic_cast<ui::ScreenChain*>(flow->get());
    REQUIRE(chain != nullptr);
    std::vector<std::string> seen;
    ui::InputEvent enter;
    enter.type = ui::InputEvent::Type::key_down;
    enter.key = ui::Key::enter;
    for (int guard = 0; guard < 40 && !finished; ++guard) {
        if (const auto* clips = dynamic_cast<const ui::VideoSequenceScreen*>(chain->current())) {
            seen.emplace_back(clips->current() != nullptr ? clips->current()->name() : std::string_view{"no clip"});
        } else {
            seen.emplace_back(chain->name());
        }
        if (look) {
            look(seen.back());
        }
        // A film with fades goes to black before the next one or the next screen comes (#1676). The screen can be gone
        // after the key, so it is looked for anew every time.
        const auto films_over = [&chain] {
            const auto* clips = dynamic_cast<const ui::VideoSequenceScreen*>(chain->current());
            return std::pair{chain->stages_started(), clips != nullptr ? clips->finished_clips() : 0};
        };
        const bool film = dynamic_cast<const ui::VideoSequenceScreen*>(chain->current()) != nullptr;
        const auto before = films_over();
        (void)chain->handle(enter);
        for (int n = 0; n < 30 && film && films_over() == before; ++n) {
            (void)chain->tick();
        }
    }
    CHECK(finished);
    return seen;
}

}  // namespace

TEST_CASE(
    "app: a look at the hall of fame: Classic writes its made-up table, the Remake stays empty (needs MOO2_LBX_DIR)",
    "[app][endgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::filesystem::path root = test::unique_root("moo2-hall-look");
    std::filesystem::create_directories(root);
    // What a start of the program in this mode shows, #1313.
    const auto look = [&](save::SidecarMode mode) {
        app::Session session;
        session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
        session.assets = std::make_unique<ui::Assets>(*session.files);
        session.game_mode = mode;
        session.hall_file = app::hall_file_in(root, mode == save::SidecarMode::classic);
        REQUIRE(app::open_hall_of_fame(session).has_value());
        return app::load_hall(session.hall_file).hall.entries;
    };
    const auto first = look(save::SidecarMode::classic);
    CHECK(first.front().score > 0);  // ten entries, the lowest first
    CHECK(look(save::SidecarMode::modern) == sim::HallOfFame{}.entries);
    CHECK(look(save::SidecarMode::classic) == first);  // the next start shows the same
}

TEST_CASE("app: Classic writes its made-up table at the next look when the first write failed (needs MOO2_LBX_DIR)",
          "[app][endgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::filesystem::path root = test::unique_root("moo2-hall-second");
    std::filesystem::create_directories(root);
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    session.game_mode = save::SidecarMode::classic;
    session.hall_file = app::hall_file_in(root, true);
    const auto look = [&session] {
        auto screen = app::open_hall_of_fame(session);
        REQUIRE(screen.has_value());
        auto shown = std::make_unique<ui::Surface>();
        (*screen)->draw(*shown);
        return shown;
    };
    std::unique_ptr<ui::Surface> first;
    {
        const DiskFullAfter disk(0);
        first = look();
        CHECK_FALSE(std::filesystem::exists(session.hall_file));
    }
    REQUIRE(session.default_hall);
    CHECK(session.default_hall->entries.front().score > session.default_hall->entries.back().score);  // as it was made
    const auto second = look();  // #1313: tried again, and the highest score still stands on top
    CHECK(std::filesystem::exists(session.hall_file));
    CHECK(std::ranges::equal(first->pixels().pixels(), second->pixels().pixels()));
}

TEST_CASE("app: the message after a score that was not saved names the file that is held (needs MOO2_LBX_DIR)",
          "[app][endgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::filesystem::path root = test::unique_root("moo2-hall-named");
    std::filesystem::create_directories(root);
    const std::filesystem::path classic = app::hall_file_in(root, true);
    std::ofstream(classic, std::ios::binary) << "held";
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    session.game_mode = save::SidecarMode::modern;
    session.hall_file = app::hall_file_in(root, false);
    session.game_end = app::GameEnd{.over = true};
    sim::ScoreView view;
    view.parts.score = 300;
    view.leader = "Leader";
    session.end_scores = {view};
    const test::HeldFile held(classic);
    if (!held.holds()) {
        SKIP("this user may read everything");
    }
    (void)run_to_the_end(session);
    const auto notice = session.file_notices.take();
    REQUIRE(notice);
    CHECK(notice->kind == app::FileNotice::Kind::hall_not_saved);
    CHECK(notice->file == classic);
}

TEST_CASE("app: the screens at the end of a game come in the original's order (needs MOO2_LBX_DIR)",
          "[app][endgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    audio::NullSink sink;
    app::Session session;
    session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    session.assets = std::make_unique<ui::Assets>(*session.files);
    session.audio_sink = &sink;
    session.game_mode = save::SidecarMode::classic;
    const auto view = [](int empire, int score, bool cheated) {
        sim::ScoreView v;
        v.empire = empire;
        v.parts.score = score;
        v.cheated = cheated;
        v.leader = "Leader";
        v.race_name = "Race";
        return v;
    };
    using Names = std::vector<std::string>;

    // Two empires took the invaders' home star: the clips, the score and the table of each. The first score enters an
    // empty table, the second one is too low for a message only when every place is taken: both have one here.
    app::GameEnd end;
    end.over = true;
    end.ending = ui::EndingCase::antaran_homeworld;
    session.game_end = end;
    session.end_scores = {view(2, 300, false), view(0, 200, false)};
    CHECK(run_to_the_end(session) == Names{"ANWINFIN", "GENWINFN", "score", "score", "hall-of-fame",  //
                                           "ANWINFIN", "GENWINFN", "score", "score", "hall-of-fame"});

    // The file at every step (#2180): Classic writes a score when its message is closed, as the original (seen
    // 2026-12-29), the Remake when the page opens. During a film nobody's score stands there yet.
    const std::filesystem::path root = test::unique_root("moo2-hall-steps");
    for (const bool classic : {true, false}) {
        INFO("classic " << classic);
        session.game_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        session.hall_file = app::hall_file_in(root / (classic ? "classic" : "remake"), classic);
        std::filesystem::create_directories(session.hall_file.parent_path());
        session.default_hall.reset();
        end.ending = ui::EndingCase::antaran_homeworld;
        session.game_end = end;
        session.end_scores = {view(2, 300, false), view(0, 200, false)};
        std::vector<std::string> steps;
        (void)run_to_the_end(session, [&](const std::string& page) {
            std::string scores;
            if (std::filesystem::exists(session.hall_file)) {
                for (const sim::HallEntry& e : app::load_hall(session.hall_file).hall.entries) {
                    scores += e.score > 0 ? " " + std::to_string(e.score) : "";
                }
            }
            steps.push_back(page + scores);
        });
        const std::string first = classic ? "score" : "score 300", second = classic ? "score 300" : "score 200 300";
        CHECK(steps == Names{"ANWINFIN", "GENWINFN", first, first, "hall-of-fame 300",  //
                             "ANWINFIN 300", "GENWINFN 300", second, second, "hall-of-fame 200 300"});
    }
    session.hall_file.clear();
    session.game_mode = save::SidecarMode::classic;

    // A score below the table has no message box; the table here is empty, so only a negative score is below it.
    end.ending = ui::EndingCase::no_human_left;
    session.game_end = end;
    session.end_scores = {view(0, -5, false)};
    CHECK(run_to_the_end(session) == Names{"LOSERFIN", "score", "hall-of-fame"});

    // After a cheat code the message comes all the same (another text).
    end.ending = ui::EndingCase::council_self_turn_end;
    session.game_end = end;
    session.end_scores = {view(0, 500, true)};
    CHECK(run_to_the_end(session) == Names{"score", "score", "hall-of-fame"});
}
