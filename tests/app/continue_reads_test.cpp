// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Continue beside a busy computer (#2904): another program holds a save between two readings of one Continue, and the
// clock is put right by seconds between two saves. Neither may bring a question. Made-up games only.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using Ask = app::ContinueStep::Ask;

namespace {

// A state on a way of its own, written so long ago. `other`: of another game.
void put(Game& g, const std::string& name, int date, const std::string& way, std::chrono::seconds ago,
         bool other = false) {
    const auto journal = std::exchange(g.session.journal, {"35000 " + way, "35001 " + way});
    save::SaveFile game = *g.session.save;
    game.header.stardate_x10 = static_cast<std::uint16_t>(date);
    game.stars[0].x = static_cast<std::uint16_t>(game.stars[0].x + (other ? 1 : 0));
    const fs::path file = g.root / name;
    fs::create_directories(g.root);
    REQUIRE(app::write_game_save(g.session, game, file).empty());
    g.session.journal = journal;
    g.session.own_files->files.erase(file);
    fs::last_write_time(file, fs::file_time_type::clock::now() - ago);
}

// Everything a step decides, as text.
std::string told(const app::ContinueStep& step) {
    std::string out =
        std::format("asks {}, opens '{}'", static_cast<int>(step.ask), step.opens.file.filename().string());
    if (step.newer) {
        const app::NewerState& n = *step.newer;
        out += std::format(", newer '{}' kind {} same {} last {} rulers '{}' '{}'", n.state.file.filename().string(),
                           static_cast<int>(n.kind), n.same, n.last, n.ruler, n.chosen_ruler);
    }
    if (step.further) {
        out += std::format(", further '{}'", step.further->file.filename().string());
    }
    return out;
}

// How long the other program has a file: for one reading, until somebody waits for it, or for good.
enum class Holds { one_reading, until_waited, for_good };

// Takes the steps of a Continue while the file of reading number `from` (and of those behind it) is held. `readings`
// gets how many there were, `waits` how often the program has waited.
struct Held {
    std::string step{};
    std::size_t readings = 0;
    int waits = 0;
    fs::path file{};  // the one that was held
};
template <class Step>
Held held_from(const fs::path& folder, std::size_t from, Holds how, const Step& step) {
    Held out;
    fs::path& file = out.file;
    bool free = false;
    const HeldAtReading reading([&](const fs::path& one) {
        if (one.parent_path() != folder) {
            return false;
        }
        const std::size_t number = ++out.readings;
        if (number == from) {
            file = one;
            return true;
        }
        return how != Holds::one_reading && !free && !file.empty() && one == file;
    });
    const InsteadOfWaiting wait([&] {
        ++out.waits;
        free = how != Holds::for_good;
        return free && out.waits < 100;
    });
    out.step = told(step());
    return out;
}

// The same while one file is held from the beginning to the end.
template <class Step>
std::string without(const fs::path& file, const Step& step) {
    const HeldAtReading reading([&file](const fs::path& one) { return one == file; });
    const InsteadOfWaiting wait([] { return false; });
    return told(step());
}

// The run of a player who stands at the map behind `maps` others, in this attempt.
campaign::Run run_at(std::size_t maps, int attempt = 1) {
    campaign::Run run{.campaign = "story", .version = "1", .sha256 = std::string(64, 'a'), .seed = 5};
    run.station = std::format("map{}", maps);
    run.attempts = attempt;
    for (std::size_t k = 0; k < maps; ++k) {
        run.results.push_back({.station = std::format("map{}", k), .result = "won", .turns = 40});
    }
    return run;
}

// A state of a campaign, written so long ago; a time below zero lies in the future.
void put_in_campaign(const fs::path& file, const campaign::Run& run, int date, std::chrono::seconds ago) {
    save::Sidecar settings;
    settings.mode = save::SidecarMode::modern;
    settings.journal = {"35000 order a"};
    settings.campaign_run = campaign::run_lines(run);
    const save::SaveFile game =
        synthetic_game(static_cast<std::uint32_t>(70 + run.results.size()), static_cast<std::uint16_t>(date));
    fs::create_directories(file.parent_path());
    const std::string error = save::write_remake_game(file, game, settings, save::kOriginNewGame, {});
    INFO(error);
    REQUIRE(error.empty());
    fs::last_write_time(file, fs::file_time_type::clock::now() - ago);
}

// The program writes this state to slot 10 now, as every automatic save does, and ends. What stood there is kept. Then
// another program begins with the answers the first one has remembered.
void save_and_restart(Game& g, const campaign::Run& run, int date) {
    const fs::path ten = g.root / "SAVE10.omsave";
    std::string remembered = g.session.options.declined_states;
    g.session.remember_options = [&remembered](const GameOptions& o) { remembered = o.declined_states; };
    auto game = std::make_shared<save::SaveFile>(*g.session.save);
    game->header.stardate_x10 = static_cast<std::uint16_t>(date);
    g.session.save = game;
    auto campaign = std::make_shared<app::CampaignGame>();
    campaign->run = run;
    g.session.campaign = campaign;
    app::Keeping keeping(g.session, app::SaveWriter::automatic, *g.session.save);
    REQUIRE(keeping.make_way(ten));
    put_in_campaign(ten, run, date, 0s);
    keeping.written();
    g.session.campaign.reset();
    g.session.remember_options = {};
    g.session.own_files = std::make_shared<app::OwnFiles>();
    g.session.options.declined_states = remembered;
}

// The file Continue asks about as a newer one; empty = it opens slot 10 without a word.
std::string asked_about(const Game& g) {
    const app::ContinueStep step = app::first_step(g.session);
    return step.ask == Ask::newer ? step.newer->state.file.filename().string() : std::string{};
}

}  // namespace

TEST_CASE("continue: a save that is held at any one reading changes nothing of what it asks (#2904)",
          "[app][saves][kept][held]") {
    Game g = running_game("openmoo2-continue-reads", save::SidecarMode::modern);
    std::string expected;
    SECTION("the save of the same turn, written just behind slot 10") {
        put(g, "SAVE10.omsave", 35030, "a", 60s);
        put(g, "AUTOSAVE.omsave", 35030, "a", 59s);
        put(g, "KEPT1.omsave", 35020, "a", 300s);
        expected = "asks 0, opens 'SAVE10.omsave'";
    }
    SECTION("the save of a closed window is the newer one") {
        put(g, "SAVE10.omsave", 35030, "a", 60s);
        put(g, "CLOSED.omsave", 35031, "a", 50s);
        put(g, "AUTOSAVE.omsave", 35031, "a", 40s);
        expected = "asks 0, opens 'CLOSED.omsave'";
    }
    SECTION("another way of the same game that is really newer") {  // #1179
        put(g, "SAVE10.omsave", 35030, "a", 60s);
        put(g, "AUTOSAVE.omsave", 35030, "b", 50s);
        expected = "asks 1, opens 'SAVE10.omsave', newer 'AUTOSAVE.omsave' kind 2 same true last true rulers ";
    }
    SECTION("a further state that is older") {
        put(g, "SAVE10.omsave", 35030, "a", 60s);
        put(g, "KEPT1.omsave", 35040, "b", 90s);
        expected = "asks 2, opens 'SAVE10.omsave', further 'KEPT1.omsave'";
    }
    const auto first = [&g] { return app::first_step(g.session); };
    const Held calm = held_from(g.root, 0, Holds::one_reading, first);
    REQUIRE(calm.step.starts_with(expected));
    REQUIRE(calm.readings > 0);
    CHECK(calm.waits == 0);
    for (const Holds how : {Holds::one_reading, Holds::until_waited}) {
        for (std::size_t from = 1; from <= calm.readings; ++from) {
            const Held held = held_from(g.root, from, how, first);
            INFO("held at reading " << from << " of " << calm.readings << ", "
                                    << (how == Holds::one_reading ? "once" : "until somebody waits"));
            CHECK(held.step == calm.step);
        }
    }
    // One that stays held is told, or it is as if it had been held from the beginning: never anything else.
    for (std::size_t from = 1; from <= calm.readings; ++from) {
        const Held held = held_from(g.root, from, Holds::for_good, first);
        INFO("held for good from reading " << from << ": " << held.file.filename() << ", " << held.step);
        CHECK((held.step == calm.step || held.step.starts_with("asks 4") || held.step == without(held.file, first)));
        CHECK(held.waits <= 1);  // the one second of a click
    }
    // The main menu only looks which buttons it has: it waits for nothing.
    for (std::size_t from = 1; from <= calm.readings; ++from) {
        bool can = false;
        const Held held = held_from(g.root, from, Holds::for_good, [&] {
            can = app::main_menu_saves(g.session).can_continue;
            return app::ContinueStep{};
        });
        CHECK(can);
        CHECK(held.waits == 0);
    }
}

TEST_CASE("continue: a save that is held behind an answer changes nothing of the next question (#2904)",
          "[app][saves][kept][held]") {
    Game g = running_game("openmoo2-continue-reads-next", save::SidecarMode::modern);
    put(g, "SAVE10.omsave", 35030, "a", 60s);
    put(g, "AUTOSAVE.omsave", 35030, "b", 50s);
    put(g, "AUTOSAVE2.omsave", 35029, "b", 55s);
    put(g, "KEPT1.omsave", 35040, "c", 90s);
    const app::ContinueStep first = app::first_step(g.session);
    REQUIRE(first.ask == Ask::newer);
    for (const bool yes : {false, true}) {
        const auto next = [&] { return app::next_step(g.session, first, yes); };
        const Held calm = held_from(g.root, 0, Holds::one_reading, next);
        for (std::size_t from = 1; from <= calm.readings; ++from) {
            const Held held = held_from(g.root, from, Holds::until_waited, next);
            INFO("yes: " << yes << ", held at reading " << from << " of " << calm.readings);
            CHECK(held.step == calm.step);
        }
    }
}

TEST_CASE("continue: a clock that is put back brings no question about what slot 10 has replaced (#2904)",
          "[app][saves][kept][wrong-clock]") {
    Game g = running_game("openmoo2-continue-clock", save::SidecarMode::modern);
    const fs::path ten = g.root / "SAVE10.omsave";
    // By seconds, as every day, and by an hour: the state of before has a time that is still to come.
    for (const std::chrono::seconds back : std::array<std::chrono::seconds, 2>{2s, 3600s}) {
        CAPTURE(back.count());
        for (const campaign::Run& next : {run_at(1), run_at(0, 2)}) {  // the next map, and a lost one begun again
            CAPTURE(next.station, next.attempts);
            fs::remove_all(g.root);
            g.session.options.declined_states.clear();
            put_in_campaign(ten, run_at(0), 35040, -back);
            save_and_restart(g, next, 35001);
            REQUIRE(fs::exists(g.root / "KEPT1.omsave"));
            CHECK(asked_about(g).empty());
            // That says nothing beside another save: without slot 10 the kept state is the newer one.
            put_in_campaign(g.root / "CLOSED.omsave", run_at(0, 3), 35002, 500s);
            fs::remove(ten);
            CHECK(asked_about(g) == "KEPT1.omsave");
        }
    }
    // With a right clock there is nothing to remember.
    fs::remove_all(g.root);
    g.session.options.declined_states.clear();
    put_in_campaign(ten, run_at(0), 35040, 60s);
    save_and_restart(g, run_at(1), 35001);
    CHECK(asked_about(g).empty());
    CHECK(g.session.options.declined_states.empty());
}

TEST_CASE("continue: a turn played on a map he went back to is always named (#2904)",
          "[app][saves][kept][wrong-clock]") {
    Game g = running_game("openmoo2-continue-went-back", save::SidecarMode::modern);
    // The save of every turn and the kept games know an earlier map, seconds after slot 10 with a later one. Nobody can
    // tell a clock that was put back from a player who went back, so he is asked.
    for (const std::string name : {"AUTOSAVE.omsave", "AUTOSAVE2.omsave", "KEPT1.omsave", "SAVE3.omsave",
                                   "QUICKSAVE.omsave", "RESCUED.omsave"}) {
        for (const std::chrono::seconds later : std::array<std::chrono::seconds, 2>{2s, 59s}) {
            CAPTURE(name, later.count());
            fs::remove_all(g.root);
            put_in_campaign(g.root / "SAVE10.omsave", run_at(2), 35001, 100s);
            put_in_campaign(g.root / name, run_at(1), 35041, 100s - later);
            CHECK(asked_about(g) == name);
        }
    }
    // He goes back to the first map, plays a turn and then goes on with the third one: the newest comes first.
    fs::remove_all(g.root);
    put_in_campaign(g.root / "SAVE10.omsave", run_at(2), 35001, 100s);
    put_in_campaign(g.root / "AUTOSAVE2.omsave", run_at(0), 35041, 70s);
    put_in_campaign(g.root / "AUTOSAVE.omsave", run_at(2), 35002, 50s);
    CHECK(asked_about(g) == "AUTOSAVE.omsave");
}

TEST_CASE("continue: every click has a second of its own, and one second only (#2904)", "[app][saves][kept][held]") {
    Game g = running_game("openmoo2-continue-second", save::SidecarMode::modern);
    put(g, "SAVE10.omsave", 35030, "a", 60s);
    put(g, "AUTOSAVE.omsave", 35030, "b", 50s);
    put(g, "AUTOSAVE2.omsave", 35029, "c", 55s, true);  // after a NO to the first one it is asked about, too
    put(g, "KEPT1.omsave", 35020, "d", 90s);
    const fs::path ten = g.root / "SAVE10.omsave", kept = g.root / "KEPT1.omsave";
    for (const fs::path& file : {ten, kept}) {  // free once: another section may have held it for good
        REQUIRE(app::read_save_slot(file, 1).state == app::SlotState::ready);
    }
    std::set<fs::path> held;
    std::size_t looks = 0;
    std::chrono::milliseconds slow{0};
    const HeldAtReading reading([&](const fs::path& file) {
        if (!held.contains(file)) {
            return false;
        }
        if (++looks; looks == 3) {  // a folder in which one look takes long
            std::this_thread::sleep_for(slow);
        }
        return true;
    });
    std::vector<InsteadOfWaiting::Until> until;  // of each wait
    std::size_t tries = 0;                       // that are still to come, then the second is over
    fs::path let_go;                             // at the next wait
    const InsteadOfWaiting wait([&](InsteadOfWaiting::Until then) {
        until.push_back(then);
        held.erase(let_go);
        return tries > 0 && tries-- > 0;
    });
    const auto waits = [&until] { return std::exchange(until, {}).size(); };

    SECTION("an answer waits again") {
        const auto no = [&g](const app::ContinueStep& step) { return app::next_step(g.session, step, false); };
        const std::string calm = told(no(no(app::first_step(g.session))));
        held = {kept};  // for good: the first answer looks at it and uses up its second
        const app::ContinueStep asked = no(app::first_step(g.session));
        REQUIRE(asked.ask == Ask::newer);
        CHECK(waits() == 1);
        held.insert(ten);  // for a moment, while he answers
        let_go = ten;
        tries = 1;
        CHECK(told(no(asked)) == calm);
        CHECK(waits() == 1);
    }
    SECTION("what stays held and is passed over costs its second once") {
        fs::remove(g.root / "AUTOSAVE.omsave");
        fs::remove(g.root / "AUTOSAVE2.omsave");
        held = {kept};
        CHECK(app::first_step(g.session).ask == Ask::nothing);
        CHECK(waits() == 1);
        CHECK(app::first_step(g.session).ask == Ask::nothing);
        CHECK(waits() == 0);
        held.clear();  // it was free meanwhile: the next time it is waited for again
        CHECK(app::first_step(g.session).ask == Ask::nothing);
        held = {kept};
        CHECK(app::first_step(g.session).ask == Ask::nothing);
        CHECK(waits() == 1);
    }
    SECTION("what he is told of is waited for at every click") {
        fs::remove(g.root / "AUTOSAVE.omsave");
        fs::remove(g.root / "AUTOSAVE2.omsave");
        held = {ten};
        for (int click = 0; click < 2; ++click) {
            CHECK(app::first_step(g.session).ask == Ask::held);
            CHECK(waits() == 1);
        }
    }
    SECTION("a look that takes more than five seconds begins no second anew") {
        fs::remove(g.root / "AUTOSAVE.omsave");
        fs::remove(g.root / "AUTOSAVE2.omsave");
        held = {kept};
        slow = 5200ms;
        tries = 2;
        CHECK(app::first_step(g.session).ask == Ask::nothing);
        REQUIRE(until.size() >= 2);
        CHECK(std::ranges::all_of(until, [&](const auto& u) { return u == until.front(); }));
    }
}
