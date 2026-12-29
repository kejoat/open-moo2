// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The program ends hard while the result of a map, the story behind it or a choice is shown (#2017): CONTINUE goes on
// behind the end of the map and not before it. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../../src/app/src/campaign_runs.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "story_program.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

TEST_CASE(
    "campaign crash: at the result, in the story and at the choice the ended map stays ended (needs MOO2_LBX_DIR)",
    "[app][campaign][saves][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    enum class Ends { result, story, choice };
    const auto package = test::sample_campaign();
    for (const Language language : {Language::english, Language::german}) {
        for (const Ends ends : {Ends::result, Ends::story, Ends::choice}) {
            INFO((language == Language::german ? "de " : "en ") << static_cast<int>(ends));
            const std::string defeat = language == Language::german ? "Niederlage: " : "Defeat: ";
            const fs::path saves = test::unique_root("campaign-crash") / "saves";
            {
                test::StoryProgram p{dir, saves, language};
                p.start(package);
                p.read();
                REQUIRE(p.top() == "galaxy-map");
                REQUIRE(app::write_auto_save(p.session).empty());  // before the turn that ends the map
                test::make_older(saves / "SAVE10.omsave", std::chrono::minutes{2});
                p.end_map("lost");  // the defeat leads on: first a story, then the choice
                REQUIRE(p.top() == "titled-box");
                while (ends != Ends::result && p.box().starts_with(defeat)) {  // it may have several pages
                    p.read(1);
                }
                if (ends == Ends::choice) {
                    p.read();
                    REQUIRE(p.top() == "choice-box");
                }
            }  // the crash
            test::StoryProgram p{dir, saves, language};
            p.go_on();
            CHECK(p.top() != "galaxy-map");
            // What was read is not told twice, what was not is.
            const bool result = p.box().starts_with(defeat);
            CHECK(result == (ends == Ends::result));
            p.read();
            CHECK(p.top() == "choice-box");
            if (p.top() == "choice-box") {
                p.choose(2);
                p.read();
                REQUIRE(p.session.campaign);
                CHECK(p.session.campaign->run.station == "storm");
                CHECK(p.session.campaign->run.results.size() == 1);
                CHECK(p.session.campaign->run.variables[0] == 1);  // the story in between has changed it
            }
            fs::remove_all(saves.parent_path());
        }
    }
}

namespace {

enum class Clock { right, ahead, behind };
// The clock while the second run is played, and after that, when the first one goes on.
struct Clocks {
    Clock second = Clock::right, then = Clock::right;
};

// The folder of the saves as the program leaves it when it ends right after one of its writes.
struct Snap {
    fs::path folder{};
    std::uint32_t played = 0;  // the number of the run played last, as far as its files tell
    std::string file{};        // written last
};

void copy_folder(const fs::path& from, const fs::path& to) {
    fs::create_directories(to);
    for (const auto& one : fs::directory_iterator(from)) {
        if (one.is_regular_file()) {
            const fs::path copy = to / one.path().filename();
            fs::copy_file(one.path(), copy, fs::copy_options::overwrite_existing);
            fs::last_write_time(copy, fs::last_write_time(one.path()));
        }
    }
}

// A state of a run in a folder: its station, and whether the map there has ended.
struct Place {
    campaign::Run run{};
    bool ended = false;
    int turns = 0;  // of its map
};
int turns_of(const save::SaveFile& game) {
    return static_cast<int>(game.header.stardate_x10) - 35000;
}
std::optional<Place> place_in(const fs::path& file) {
    if (file.extension() == campaign::kRunSuffix) {
        std::ifstream in(file, std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
        const auto run = campaign::read_run_file(bytes);
        return run ? std::optional{Place{.run = run->last()}} : std::nullopt;
    }
    if (file.extension() != save::kRemakeSuffix) {
        return std::nullopt;
    }
    const auto save = save::load_save_with_sidecar(file);
    if (!save || !save->sidecar) {
        return std::nullopt;
    }
    const auto run = campaign::parse_run(save->sidecar->campaign_run);
    const auto map = campaign::parse_mission(save->sidecar->campaign_map);
    return run && map ? std::optional{Place{.run = *run, .ended = !map->result.empty(), .turns = turns_of(save->save)}}
                      : std::nullopt;
}

// How far along the way of this test: letter, lamps, retreat, crossing, storm, dawn, tower, and the turns of a map.
int rank_of(const Place& p) {
    const std::vector<std::string> way{"letter", "lamps", "retreat", "crossing", "storm", "dawn", "tower"};
    const auto at = std::ranges::find(way, p.run.station);
    REQUIRE(at != way.end());
    constexpr int kMostTurns = 50;
    REQUIRE(p.turns < kMostTurns);
    return kMostTurns * (2 * static_cast<int>(at - way.begin()) + (p.ended ? 1 : 0)) + p.turns;
}
int furthest(const fs::path& folder, std::uint32_t run) {
    int out = -1;
    for (const auto& one : fs::directory_iterator(folder)) {
        if (const auto place = place_in(one.path()); place && place->run.again == run) {
            out = std::max(out, rank_of(*place));
        }
    }
    return out;
}

// Where the program stands after CONTINUE.
std::optional<Place> stands(test::StoryProgram& p) {
    if (p.session.campaign) {
        return Place{.run = p.session.campaign->run,
                     .ended = p.session.campaign->map_ended(),
                     .turns = turns_of(*p.session.save)};
    }
    return p.session.campaign_way ? std::optional{Place{.run = p.session.campaign_way->file.last()}} : std::nullopt;
}

struct Went {
    std::optional<Place> place{};
    std::vector<std::string> asked{};
};
// Starts a program on the folder and presses CONTINUE; `yes` = at which question he says YES, from 0.
Went go_on_in(const std::string& dir, const fs::path& folder, std::size_t yes) {
    test::StoryProgram p{dir, folder};
    Went out;
    if (!app::main_menu_saves(p.session).can_continue) {
        return out;
    }
    p.go_on();
    const auto question = [&]() -> const ui::ConfirmBoxScreen* {
        return dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
    };
    while (question() != nullptr && out.asked.size() < 8) {
        out.asked.push_back(question()->text());
        if (out.asked.size() == yes + 1) {
            p.press(ui::Key::character, 'y');
        } else {
            p.press(ui::Key::escape);
        }
    }
    out.place = stands(p);
    return out;
}

// Plays two runs in turn and takes a picture of the folder after every write. The first part is written with a right
// clock, long ago; the rest with these. The second map of the first run has three saves: its start, one of the player's
// own, and the one of the program.
std::vector<Snap> play_two(const std::string& dir, const fs::path& root, Clocks clocks) {
    const fs::path saves = root / "saves";
    std::vector<Snap> out;
    std::uint32_t played = 0;
    bool recorded = false;
    Clock clock = clocks.second;
    int written = 0;
    const AfterEachWrite watch([&](const fs::path& file) {
        if (file.parent_path() != saves) {
            return;
        }
        ++written;
        const auto now = fs::file_time_type::clock::now();
        // Each write a second later than the one before, on any disk.
        const auto step = std::chrono::seconds{written};
        constexpr auto kYear = std::chrono::hours{24 * 365};
        const auto time = !recorded               ? now - std::chrono::hours{5} + step
                          : clock == Clock::right ? now - std::chrono::hours{1} + step
                          : clock == Clock::ahead ? now + kYear + step
                                                  : now - 26 * kYear + step;
        fs::last_write_time(file, time);
        if (const auto place = place_in(file); place && !file.filename().string().starts_with("KEPT")) {
            played = place->run.again;
        }
        // Between his answers and the file they are about he may stand at either run.
        if (recorded && file.extension() != ".ini") {
            const fs::path to = root / "snaps" / std::to_string(out.size());
            copy_folder(saves, to);
            out.push_back({to, played, file.filename().string()});
        }
    });
    const auto turn = [](test::StoryProgram& p) {
        const std::string error = app::end_turn(p.session);
        INFO(error);
        REQUIRE(error.empty());
        p.session.pending_reports.clear();
        p.session.pending_news.clear();
    };
    const auto to_choice = [&](test::StoryProgram& p) {
        p.start(test::sample_campaign());
        p.read();
        REQUIRE(p.top() == "galaxy-map");
        turn(p);
        p.end_map("lost");
        p.read();
        REQUIRE(p.top() == "choice-box");
    };
    {  // the first run, up to its second map
        test::StoryProgram p{dir, saves};
        to_choice(p);
        p.choose(2);
        p.read();
        REQUIRE(p.session.campaign);
        REQUIRE(app::write_auto_save(p.session).empty());
        turn(p);
        REQUIRE(app::save_to_slot(p.session, 3, "mine").empty());
    }
    recorded = true;
    {  // the second one, up to the choice; the same seed, so it gets a number of its own
        test::StoryProgram p{dir, saves};
        to_choice(p);
    }
    clock = clocks.then;
    {  // the first one again, to the last words of its ending
        test::StoryProgram p{dir, saves};
        auto runs = app::stored_runs(p.session);
        const auto first = std::ranges::find_if(runs, [](const app::StoredRun& r) { return r.file.last().again == 0; });
        REQUIRE(first != runs.end());
        p.stack.request(app::go_on_with(p.options, p.session, *first));
        p.read();
        REQUIRE(p.session.campaign);
        REQUIRE(p.session.campaign->run.station == "storm");
        REQUIRE(turns_of(*p.session.save) == 1);
        turn(p);
        REQUIRE(app::write_auto_save(p.session).empty());
        turn(p);
        REQUIRE(app::write_auto_save(p.session).empty());
        p.end_map("won");
        while (p.top() == "titled-box" && p.session.campaign_way->file.last().station != "tower") {
            p.read(1);
        }
        REQUIRE(p.session.campaign_way->file.last().station == "tower");
    }
    return out;
}

}  // namespace

TEST_CASE("campaign crash: after any write Continue and Go on lead to the furthest state (needs MOO2_LBX_DIR)",
          "[app][campaign][saves][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    using enum Clock;
    for (const Clocks clocks : {Clocks{right, right}, Clocks{ahead, ahead}, Clocks{behind, behind},
                                Clocks{ahead, right}, Clocks{behind, right}, Clocks{right, behind}}) {
        const fs::path root = test::unique_root("campaign-crash-any");
        fs::remove_all(root);
        const std::vector<Snap> snaps = play_two(dir, root, clocks);
        CHECK(snaps.size() >= 13);
        std::set<std::uint32_t> seen;
        for (std::size_t i = 0; i < snaps.size(); ++i) {
            const Snap& snap = snaps[i];
            seen.insert(snap.played);
            const int far = furthest(snap.folder, snap.played);
            INFO("clock " << static_cast<int>(clocks.second) << static_cast<int>(clocks.then) << ", write " << i << " "
                          << snap.file << ", run " << snap.played << ", furthest " << far);
            const auto arrived = [&](const Went& went) {
                return went.place && went.place->run.again == snap.played && rank_of(*went.place) >= far;
            };
            // A copy for every start: going on writes.
            auto copy = [&, n = 0]() mutable {
                const fs::path to = root / "starts" / std::to_string(i) / std::to_string(n++);
                copy_folder(snap.folder, to);
                return to;
            };
            fs::path folder = copy();
            Went went = go_on_in(dir, folder, 0);
            if (clocks.second == right && clocks.then == right) {
                // Only about his own save, which is further than slot 10, as in every game.
                for (const std::string& text : went.asked) {
                    INFO("asked: " << text);
                    CHECK(text.find("clock") == std::string::npos);
                }
            }
            // After a wrong clock the player answers; one of the questions, or the last NO, leads there.
            std::vector<std::string> named = went.asked;
            std::size_t yes = 0;
            while (!arrived(went) && yes < 8) {
                folder = copy();
                went = go_on_in(dir, folder, ++yes);
                named = went.asked;
            }
            INFO("asked " << named.size() << (named.empty() ? "" : ": " + named.back()));
            CHECK(arrived(went));
            CHECK(std::set<std::string>(named.begin(), named.end()).size() == named.size());  // nothing twice in a row
            // The program ends hard once more: the same place, and the run he said YES to is not asked about again. A
            // NO counts only once he has played on, as with the saves.
            const bool agreed = named.size() == yes + 1;
            const Went again = go_on_in(dir, folder, 0);
            for (const std::string& text : again.asked) {
                INFO("again: " << text);
                const bool about_run = text.find("The clock was wrong once") != std::string::npos;
                CHECK_FALSE((agreed && about_run && text == named.back()));
            }
            if (again.asked.empty()) {
                CHECK(arrived(again));
            }
            // Go on in the list of campaigns takes the run played last, whatever the clock said.
            folder = copy();
            test::StoryProgram p{dir, folder};
            const auto runs = app::stored_runs(p.session);
            const auto open = std::ranges::find_if(runs, app::can_go_on);
            const bool of_played = open != runs.end() && open->file.last().again == snap.played;
            CHECK((of_played || open == runs.end() || !snap.file.starts_with("RUN")));
            if (of_played) {  // else the first turn of the new run has not ended, and it has no file yet
                p.stack.request(app::go_on_with(p.options, p.session, *open));
                CHECK(p.top() != "confirm-box");
                const auto place = stands(p);
                REQUIRE(place.has_value());
                CHECK(place->run.again == snap.played);
                CHECK(rank_of(*place) >= far);
            }
        }
        CHECK(seen == std::set<std::uint32_t>{0, 1});
        fs::remove_all(root);
    }
}

namespace {

// A question and the offer to stay wait behind the end of the map; the player answers, then stays on the map or goes
// on. The folder is kept after every write and right after every answer, whose reply nobody has read yet, with the map
// as it was then and what he has answered so far.
struct AskSnap {
    fs::path folder{};
    std::string file{};
    sim::MissionState state{};
    std::string answers{};
};
std::vector<AskSnap> play_questions(const std::string& dir, const fs::path& root, Clock clock, bool stays) {
    const fs::path saves = root / "saves";
    std::vector<AskSnap> out;
    test::StoryProgram p{dir, saves};
    p.start(test::sample_campaign("the-visitors"));
    p.read();
    p.choose(1);
    p.read();
    REQUIRE(p.top() == "galaxy-map");
    const std::string error = app::end_turn(p.session);
    INFO(error);
    REQUIRE(error.empty());
    p.session.pending_reports.clear();
    p.session.pending_news.clear();
    REQUIRE(app::write_auto_save(p.session).empty());
    for (const auto& one : fs::directory_iterator(saves)) {
        test::make_older(one.path(), std::chrono::minutes{120});
    }
    std::string given;
    int written = 0;
    const AfterEachWrite watch([&](const fs::path& file) {
        if (file.parent_path() != saves || file.extension() == ".ini") {
            return;
        }
        constexpr auto kYear = std::chrono::hours{24 * 365};
        const auto now = fs::file_time_type::clock::now() + std::chrono::seconds{++written};
        fs::last_write_time(file, clock == Clock::right   ? now - std::chrono::hours{1}
                                  : clock == Clock::ahead ? now + kYear
                                                          : now - 26 * kYear);
        const fs::path to = root / "snaps" / std::to_string(out.size());
        copy_folder(saves, to);
        out.push_back({to, file.filename().string(), p.session.campaign->state, given});
    });
    p.end_map_as([](sim::MissionState& state) {
        state.result = "won";
        state.goals[0].state = sim::GoalState::reached;
        state.play_on = sim::PlayOn::offered;
        state.scenes = {{.scene = 1, .turn = 1}};  // the cold guest
    });
    const auto answer = [&](std::size_t option, const std::string& name) {
        p.read();
        REQUIRE(p.top() == "choice-box");
        given += name;
        const sim::MissionState before = p.session.campaign->state;
        p.choose(option);
        for (int n = 0; n < 20 && p.session.campaign && p.session.campaign->state == before; ++n) {
            p.stack.tick();
        }
        CHECK_FALSE(p.session.campaign->state == before);
        const fs::path to = root / "snaps" / std::to_string(out.size());
        copy_folder(saves, to);
        out.push_back({to, "nothing more", p.session.campaign->state, given});
    };
    answer(0, "why ");  // it asks once more
    answer(0, "out ");  // some lamps go out; "why" is not offered again
    answer(stays ? 1 : 0, stays ? "stays" : "goes");
    if (stays) {
        CHECK(p.top() == "galaxy-map");
    }
    return out;
}

}  // namespace

TEST_CASE(
    "campaign crash: a question behind the end of a map comes again, an answer and the wish to stay are kept "
    "(needs MOO2_LBX_DIR)",
    "[app][campaign][saves][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool stays : {true, false}) {
        for (const Clock clock : {Clock::right, Clock::ahead, Clock::behind}) {
            const fs::path root = test::unique_root("campaign-crash-asks");
            fs::remove_all(root);
            const std::vector<AskSnap> snaps = play_questions(dir, root, clock, stays);
            CHECK(snaps.size() >= 5);
            std::set<std::string> seen;
            for (std::size_t i = 0; i < snaps.size(); ++i) {
                const AskSnap& snap = snaps[i];
                if (snap.file.starts_with("KEPT")) {
                    continue;  // a copy of the state before: that one still counts
                }
                seen.insert(snap.answers);
                for (const bool from_list : {false, true}) {
                    INFO("stays " << stays << ", clock " << static_cast<int>(clock) << ", write " << i << " "
                                  << snap.file << " after '" << snap.answers << "', from the list " << from_list);
                    const fs::path folder = root / "starts" / std::to_string(i) / (from_list ? "list" : "menu");
                    copy_folder(snap.folder, folder);
                    test::StoryProgram p{dir, folder};
                    if (from_list) {
                        const auto runs = app::stored_runs(p.session);
                        REQUIRE(runs.size() == 1);
                        p.stack.request(app::go_on_with(p.options, p.session, runs.front()));
                        CHECK(p.top() != "confirm-box");
                    } else {
                        p.go_on();
                        for (int n = 0; n < 5 && p.top() == "confirm-box"; ++n) {
                            const auto* asks = dynamic_cast<const ui::ConfirmBoxScreen*>(p.stack.top());
                            INFO("asked: " << (asks == nullptr ? "" : asks->text()));
                            CHECK(clock != Clock::right);
                            const bool about_run =
                                asks != nullptr && asks->text().find("campaign \"") != std::string::npos;
                            about_run ? p.press(ui::Key::character, 'y') : p.press(ui::Key::escape);
                        }
                    }
                    if (snap.answers.ends_with("goes")) {
                        // The story goes on, and nothing of the end is asked again.
                        CHECK_FALSE(p.session.campaign);
                        REQUIRE(p.session.campaign_way);
                        const campaign::RunFile& way = p.session.campaign_way->file;
                        CHECK(way.last().station == "morning");
                        CHECK(way.last().variables == snap.state.variables);
                        // One entry of the station, though an answer has changed the story.
                        CHECK(std::ranges::count_if(way.entrances, [](const campaign::Entrance& e) {
                                  return e.run.station == "morning";
                              }) == 1);
                        continue;
                    }
                    REQUIRE(p.session.campaign);
                    CHECK(p.session.campaign->state == snap.state);
                    if (snap.answers.ends_with("stays")) {
                        CHECK_FALSE(app::campaign_map_ended(p.session));
                        continue;
                    }
                    for (int n = 0; n < 10 && p.top() == "galaxy-map"; ++n) {
                        p.stack.tick();
                    }
                    p.read();
                    REQUIRE(p.top() == "choice-box");
                    if (snap.answers == "why out " && snap.state.scenes.empty()) {  // only the offer is open
                        p.choose(0);
                        p.read();
                        CHECK(app::stored_runs(p.session).front().file.last().station == "morning");
                        // He reads to the end, and the run is over: nothing is asked again.
                        for (int n = 0; n < 5 && p.top() == "choice-box"; ++n) {
                            p.choose(0);
                            p.read();
                        }
                        CHECK(p.top() == "main-menu");
                        CHECK(app::stored_runs(p.session).front().file.finished);
                    }
                }
            }
            CHECK(seen == std::set<std::string>{"", "why ", "why out ", stays ? "why out stays" : "why out goes"});
            fs::remove_all(root);
        }
    }
}

TEST_CASE(
    "campaign crash: when the game cannot be saved the victory still counts, not the question (needs MOO2_LBX_DIR)",
    "[app][campaign][saves][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // A question behind the end, or only the offer to stay, which he takes.
    for (const bool stays : {false, true}) {
        CAPTURE(stays);
        const fs::path root = test::unique_root("campaign-crash-asks-full");
        fs::remove_all(root);
        const fs::path saves = root / "saves";
        {
            test::StoryProgram p{dir, saves};
            p.start(test::sample_campaign("the-visitors"));
            p.read();
            p.choose(1);
            p.read();
            const std::string error = app::end_turn(p.session);
            INFO(error);
            REQUIRE(error.empty());
            p.session.pending_reports.clear();
            p.session.pending_news.clear();
            REQUIRE(app::write_auto_save(p.session).empty());
            test::make_older(saves / "SAVE10.omsave", std::chrono::minutes{5});
            // Neither slot 10 nor the second place can be written, the file of the run can.
            fs::create_directories(saves / "CLOSED.omsave");
            const DiskFullAfter disk(1000, "SAVE10.omsave");
            p.end_map_as([stays](sim::MissionState& state) {
                state.result = "won";
                state.goals[0].state = sim::GoalState::reached;
                state.play_on = stays ? sim::PlayOn::offered : sim::PlayOn::none;
                state.scenes.clear();
                if (!stays) {
                    state.scenes = {{.scene = 1, .turn = 1}};
                }
            });
            p.read();
            REQUIRE(p.top() == "choice-box");  // it is asked all the same
            if (stays) {
                p.choose(1);
                p.read();
                REQUIRE(p.session.campaign);
                CHECK(p.session.campaign->state.play_on == sim::PlayOn::chosen);
            }
        }
        fs::remove_all(saves / "CLOSED.omsave");
        test::StoryProgram p{dir, saves};
        p.go_on();
        CHECK_FALSE(p.session.campaign);
        REQUIRE(p.session.campaign_way);
        CHECK(p.session.campaign_way->file.last().station == "morning");
        fs::remove_all(root);
    }
}
