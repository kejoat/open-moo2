// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the readers of lines and small files (#1045): what waits in a save (turn, windows, notes, log,
// build items, exploring ships, records of the empires, what an order of this turn has changed), the sidecar, and the
// program's own small files. The first byte chooses the reader. What a reader takes, its writer writes so that it reads
// the same again. Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_lines
// <corpus dir> Seeds: py -3 -I tests/fuzz/make_reader_seeds.py
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/build_lists.hpp"
#include "openmoo2/app/display_store.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/saved_seats.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/core/map_notes.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/core/rule_file.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/person_numbers.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/sim/empire_record.hpp"
#include "openmoo2/sim/hall_of_fame.hpp"
#include "openmoo2/sim/last_race.hpp"

using namespace openmoo2;

namespace {

using Lines = std::vector<std::string>;

void must(bool holds) {
    if (!holds) {
        __builtin_trap();
    }
}

Lines lines_of(std::string_view text) {
    Lines out;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        out.emplace_back(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

void waiting_turn(const Lines& lines) {
    const auto record = app::parse_turn_record(lines);
    if (!record) {
        return;
    }
    const Lines written = app::format_turn_record(*record);
    const auto again = app::parse_turn_record(written);
    must(again.has_value() && app::format_turn_record(*again) == written);
}

void windows(const Lines& lines) {
    const Lines written = app::format_waiting_windows(app::parse_waiting_windows(lines));
    must(app::format_waiting_windows(app::parse_waiting_windows(written)) == written);
}

void notes(const Lines& lines) {
    MapNotes first;
    for (const std::string& line : lines) {
        (void)first.add_line(line);
    }
    MapNotes second;
    for (const std::string& line : first.to_lines()) {
        must(second.add_line(line));
    }
    must(first == second);
}

void message_log(const Lines& lines) {
    const Lines written = MessageLog::from_lines(lines, 50).to_lines();
    std::size_t skipped = 0;
    must(MessageLog::from_lines(written, 50, &skipped).to_lines() == written && skipped == 0);
}

// Waiting build items and exploring ships through the session: one entry for a colony and for a ship.
void waiting_items(const Lines& lines) {
    app::Session session;
    session.sidecar = save::Sidecar{};
    session.sidecar->build_waits = lines;
    session.sidecar->scouts = lines;
    app::restore_build_waits(session);
    app::restore_scouts(session);
    std::set<std::pair<int, int>> colonies;
    for (const BuildWait& w : session.build_waits) {
        must(colonies.emplace(w.empire, w.colony).second);
    }
    std::set<std::pair<int, int>> ships;
    for (const Scout& s : session.scouts) {
        must(ships.emplace(s.empire, s.ship).second);
    }
    const Lines waits = app::build_wait_lines(session);
    const Lines scouts = app::scout_lines(session);
    session.sidecar->build_waits = waits;
    session.sidecar->scouts = scouts;
    app::restore_build_waits(session);
    app::restore_scouts(session);
    must(app::build_wait_lines(session) == waits && app::scout_lines(session) == scouts);
}

save::SaveFile two_people() {
    save::SaveFile game;
    game.player_count = 2;
    game.players.resize(2);
    for (save::Player& player : game.players) {
        player.raw[save::kSeatControlOffset] = save::kHumanControl;
    }
    return game;
}

// The people of a network game: what is read is written again, and only living people of the game have a line.
void net_seats(const Lines& lines) {
    app::Session session;
    session.game_mode = save::SidecarMode::modern;
    session.save = std::make_shared<const save::SaveFile>(two_people());
    app::restore_saved_seats(session, lines);
    must(session.seats_elsewhere.size() <= 2 && session.far_news.size() <= 2);
    const Lines written = app::saved_seat_lines(session);
    app::restore_saved_seats(session, written);
    must(app::saved_seat_lines(session) == written);
}

// The numbers of people at other computers: whatever the lines say, no number leads out of the tables.
void person_numbers(const Lines& lines) {
    save::SaveFile game;
    game.planets.resize(save::kPlanetSlots);
    game.colonies.resize(save::kColonySlots);
    game.ships.resize(save::kShipSlots);
    const save::PersonNumbers read = save::parse_number_lines(lines, 1, game);
    must(read.planets.size() <= game.planets.size() && read.colonies.size() <= game.colonies.size() &&
         read.ships.size() <= game.ships.size());
    for (const std::uint16_t planet : read.planets) {
        must(planet < game.planets.size());
    }
    for (const auto& ship : read.ships) {
        must(ship.slot == save::kNoRecord || ship.slot < game.ships.size());
    }
    must(save::parse_number_lines(save::number_lines(1, read), 1, game) == read);
}

// What the orders of this turn have changed at once (#2355): one note of a kind for each ship and colony, and
// the turns of the whole table are those of every single ship. The game has date 0, two empires and ships off the map.
void before_orders(const Lines& lines) {
    constexpr std::size_t kColonies = 4, kShips = 6;
    save::SaveFile game;
    game.star_count = 3;
    game.player_count = 2;
    game.stars.resize(game.star_count);
    game.planets.resize(3);
    game.colonies.resize(kColonies);
    game.ships.resize(kShips);
    for (std::size_t k = 0; k < kShips; ++k) {
        game.ships[k].mode = k % 2 == 0 ? std::uint8_t{1} : save::kShipFreeMode;
    }
    save::read_before_orders(game, lines);
    must(game.before_orders.ships.size() <= kShips && game.before_orders.colonies.size() <= kColonies &&
         game.before_orders.turns.size() <= kShips * (game.player_count + std::size_t{1}));
    const Lines written = save::before_orders_lines(game);
    save::SaveFile again = game;
    save::read_before_orders(again, written);
    must(save::before_orders_lines(again) == written);
    for (const int viewer : {0, 1, 2}) {
        std::optional<save::SaveFile> copy;
        const save::SaveFile& seen = save::with_held_turns(game, viewer, copy);
        for (std::size_t k = 0; k < kShips; ++k) {
            must(save::shown_ship(seen, k).trip_turns_left == save::shown_turns(game, k, viewer));
        }
        (void)save::as_seen_by(game, viewer);
    }
}

// The records of the empires (#2416): the turns rise, and what is written reads the same.
void empire_records(const Lines& lines) {
    const sim::EmpireRecords read = sim::records_from_lines(lines);
    for (const sim::EmpireRecord& r : read) {
        must(r.turns.size() <= sim::kMostRecordTurns && (!r.empty() || r == sim::EmpireRecord{}));
        for (std::size_t i = 0; i + 1 < r.turns.size(); ++i) {
            must(r.turns[i].turn < r.turns[i + 1].turn);
        }
    }
    std::size_t skipped = 0;
    must(sim::records_from_lines(sim::record_lines(read), &skipped) == read && skipped == 0);
}

void sidecar(std::string_view text) {
    const auto read = save::parse_sidecar(text, "fuzz.openmoo2");
    if (!read) {
        return;
    }
    if (const auto written = save::serialize_sidecar(*read, "fuzz.openmoo2")) {
        must(save::parse_sidecar(*written, "fuzz.openmoo2").has_value());
    }
}

void small_files(std::string_view text, std::span<const std::uint8_t> bytes) {
    if (const auto race = sim::parse_last_race(text)) {
        must(sim::parse_last_race(sim::to_text(*race)).has_value());
    }
    if (const auto memory = app::parse_display_memory(text)) {
        const std::string written = app::format_display_memory(*memory);
        const auto again = app::parse_display_memory(written);
        must(again && app::format_display_memory(*again) == written);
    }
    if (const auto hall = sim::HallOfFame::parse(bytes)) {
        const auto written = hall->serialize();
        const auto again = sim::HallOfFame::parse(written);
        must(again.has_value() && again->serialize() == written);
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size == 0) {
        return 0;
    }
    const std::span<const std::uint8_t> bytes(data + 1, size - 1);
    const std::string text(bytes.begin(), bytes.end());
    switch (data[0] % 12) {
        case 0:
            waiting_turn(lines_of(text));
            break;
        case 1:
            windows(lines_of(text));
            break;
        case 2:
            notes(lines_of(text));
            break;
        case 3:
            message_log(lines_of(text));
            break;
        case 4:
            waiting_items(lines_of(text));
            break;
        case 5:
            sidecar(text);
            break;
        case 6:
            small_files(text, bytes);
            break;
        case 7:
            (void)RuleFile::parse(text, "fuzz.rules");
            break;
        case 8:
            person_numbers(lines_of(text));
            break;
        case 9:
            before_orders(lines_of(text));
            break;
        case 11:
            net_seats(lines_of(text));
            break;
        default:
            empire_records(lines_of(text));
            break;
    }
    return 0;
}
