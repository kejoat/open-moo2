// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The records of the people's empires in whole games (#2416): every turn end adds to them, everybody has only his own,
// also at another computer, the save keeps them, Classic notes nothing, and the turns are the same with and without.
// Made-up data.
#include "openmoo2/app/empire_records.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/sim/empire_record.hpp"
#include "running_game.hpp"
#include "two_tables.hpp"

using two_tables::TwoTables;

namespace {

bool holds(const std::vector<std::uint8_t>& bytes, const std::string& words) {
    return !std::ranges::search(bytes, words).empty();
}

}  // namespace

TEST_CASE("empire records: two people, one of them elsewhere, each with his own (#2416)",
          "[app][record][hotseat][one-door]") {
    const fs::path data = test::make_galaxy_data("openmoo2-records");
    TwoTables t(data, 2, {1});
    CHECK_FALSE(t.host->records);
    constexpr int kTurns = 6;
    int played = 0;
    for (; played < kTurns && !t.over(); ++played) {
        t.turn(played);
    }
    REQUIRE(played > 2);
    REQUIRE(t.host->records);
    REQUIRE(t.one->records);
    CHECK(*t.host->records == *t.one->records);  // it does not matter where they sit
    const sim::EmpireRecords& all = *t.host->records;
    for (std::size_t e = 0; e < all.size(); ++e) {
        CAPTURE(e);
        CHECK(all[e].empty() == (e >= 2));  // of the computer players nothing is noted
    }
    REQUIRE(all[1].turns.size() == static_cast<std::size_t>(played) + 1);  // the beginning and every turn
    CHECK(all[1].since == all[1].turns.front().turn);
    CHECK(all[1].turns.back() == sim::turn_numbers(two_tables::state_of(*t.host->save), 1));

    // At the other computer: his own record without the planets' numbers, and nothing of the other person.
    if (!t.over()) {
        t.sit(0);
        t.end_seat(0);
        t.sit(1);
        const app::Session& guest = *t.guests.at(1);
        REQUIRE(guest.records);
        CHECK(guest.records->at(0).empty());
        sim::EmpireRecord mine = all[1];
        CHECK_FALSE(mine.planets.empty());
        mine.planets.clear();
        CHECK(guest.records->at(1) == mine);
        // Both pages show him the same as at one computer, but for the save, which lies elsewhere.
        const auto far = app::own_info_pages(guest, two_tables::state_of(*guest.save));
        REQUIRE(far);
        CHECK(far->turns.size() == mine.turns.size());
        CHECK(far->turns.back() == sim::turn_numbers(two_tables::state_of(*guest.save), 1));
    }
    const auto his = save::copy_sidecar_for(app::make_sidecar(*t.host), *t.host->save, 1).statistics;
    CHECK_FALSE(his.empty());
    CHECK(std::ranges::count_if(his, [](const std::string& line) { return line.starts_with('@'); }) == 1);
    CHECK(std::ranges::none_of(his, sim::is_planets_line));

    // The save.
    const save::Sidecar beside = app::make_sidecar(*t.host);
    const auto bytes = app::copy_to_bytes(*t.host->save, beside);
    REQUIRE(bytes.has_value());
    CHECK(holds(*bytes, "stat"));
    const auto read = app::copy_from_bytes(*bytes);
    REQUIRE(read.has_value());
    app::Session loaded;
    loaded.sidecar = read->beside;
    app::restore_empire_records(loaded);
    REQUIRE(loaded.records);
    CHECK(*loaded.records == all);
    t.host->forget_game();
    CHECK_FALSE(t.host->records);
}

TEST_CASE("empire records: a game of the Remake begins them with the first turn, Classic never (#2416)",
          "[app][record][classic]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool remake = mode == save::SidecarMode::modern;
        CAPTURE(remake);
        auto g = test::saves::running_game(remake ? "openmoo2-record-remake" : "openmoo2-record-classic", mode);
        // Before the first turn the pages show this moment, and nothing is saved for it.
        CHECK_FALSE(g.session.records);
        const auto now = two_tables::state_of(*g.session.save);
        const auto first = app::own_info_pages(g.session, now);
        CHECK((first != nullptr) == remake);
        if (first) {
            CHECK(first->turns.size() == 1);
            CHECK(first->since == ui::shown_turn(1));
            CHECK(first->wars.empty());
            CHECK_FALSE(first->game.empty());
        }
        CHECK(app::make_sidecar(g.session).statistics.empty());
        for (int turn = 0; turn < 3; ++turn) {
            const std::string error = app::end_turn(g.session);
            INFO(error);
            REQUIRE(error.empty());
        }
        CHECK((g.session.records != nullptr) == remake);
        CHECK(app::make_sidecar(g.session).statistics.empty() != remake);
        if (remake) {
            const sim::EmpireRecord& r = g.session.records->at(g.session.viewer);
            CHECK(r.turns.size() == 4);
            CHECK(r.since == 1);
        }
    }
}

TEST_CASE("empire records: scrapped ships are counted once and only when the order stands (#2416)",
          "[app][record][undo]") {
    auto g = test::saves::running_game("openmoo2-record-scrap", save::SidecarMode::modern);
    REQUIRE(app::end_turn(g.session).empty());
    const auto scrapped = [&g] {
        const auto shown = app::own_info_pages(g.session, two_tables::state_of(*g.session.save));
        REQUIRE(shown);
        return shown->counts.back().value;
    };
    CHECK(scrapped() == "0");
    const auto date = std::to_string(save::full_stardate(*g.session.save));
    const auto me = std::to_string(g.session.viewer);
    const auto journal = g.session.journal.size();
    g.session.journal.push_back(date + " scrap " + me + " 4 17");
    g.session.journal.push_back(date + " + 18 19");              // the same order goes on
    g.session.journal.push_back(date + " scrap 7" + me + " 5");  // of another empire
    g.session.journal.push_back("35000 scrap " + me + " 6");     // of an older turn
    CHECK(scrapped() == "4");
    g.session.journal.resize(journal);  // taken back
    CHECK(scrapped() == "0");
    g.session.journal.push_back(date + " scrap " + me + " 4 17");
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(g.session.records->at(g.session.viewer).ships_scrapped == 2);
    CHECK(scrapped() == "2");
}
