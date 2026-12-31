// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The secrets of the seats of network games for the next start of the program (#2766, docs/design/network-library.md
// section 11): `network-seats.txt` beside the settings, for the person's own account only (core/private_file.hpp).
// At the computer that decides one entry for each seat of a game, at that of a guest one for each place where he has a
// seat. Never in a save, the log, a crash report or a recording. An entry that is damaged does not count: that seat
// needs a new code.
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "openmoo2/app/net_messages.hpp"

namespace openmoo2::app {

class SeatStore {
public:
    using Seats = std::map<sim::PlayerId, SeatSecret>;
    static constexpr std::size_t kMostGames = 16;  // of each kind; the one that was used longest ago goes

    // Reads and writes nothing yet. Every call looks at the file anew: two programs may run.
    explicit SeatStore(std::filesystem::path file) : file_(std::move(file)) {}
    [[nodiscard]] const std::filesystem::path& file() const noexcept { return file_; }

    // The seats of the game with this number (Session::net_game_id). Two with one secret count both as damaged.
    [[nodiscard]] Seats seats_of(const std::string& game) const;
    // Takes the place of what was kept for the game; no seats = nothing of it stays. False: it could not be written,
    // the log says why.
    bool keep_seats(const std::string& game, const Seats& seats);

    // The seat of a guest at an address, as he types it.
    [[nodiscard]] std::optional<SeatSecret> seat_at(const std::string& place) const;
    bool keep_seat_at(const std::string& place, const SeatSecret& secret);

private:
    std::filesystem::path file_;
};

// 32 hexadecimal digits, the number of a game.
[[nodiscard]] bool is_game_id(std::string_view text) noexcept;
[[nodiscard]] std::string game_id_from(const SeatSecret& luck);

}  // namespace openmoo2::app
