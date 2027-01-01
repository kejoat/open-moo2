// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The messages of a network game as bytes (docs/design/network-messages.md sections 3 and 4): what the one door says
// and hears (door.hpp), and what comes before it (who are you, do we have the same rules, which seat is mine). Each
// kind has a largest size. Every write_...() names what it cannot say, every read_...() takes nothing that breaks a
// limit; whatever a message may hold stands once in net_messages.cpp for both directions.
//
// Nothing about the computer is in any of them: no folder, no name of a file, no name of a user. What a person may not
// know of the game never gets here (save/player_copy.hpp, door_host.cpp).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/app/door.hpp"
#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/game_to_be.hpp"
#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/net/channel.hpp"
#include "openmoo2/net/wire.hpp"

namespace openmoo2::app {

// Changes with every change of a form below. Two programs of the same build have the same one; it is asked first so
// that programs of all versions can tell each other which they are.
inline constexpr std::uint16_t kNetForm = 10;

// The numbers go over the line.
enum class NetKind : std::uint8_t {
    hello = 1,
    list,       // GameList
    seat,       // SeatWord
    request,    // Request, all but the two with lines of his own
    own_lines,  // Request::Keep, Request::Done
    answer,     // Answer
    question,   // TurnQuestion
    reply,      // NetReply
    turn,       // TurnWord
    room,       // RoomWord
    choice,     // ChoiceWord
};
inline constexpr NetKind kLastNetKind = NetKind::choice;
// The largest size of a kind; 0 = there is no such kind.
[[nodiscard]] std::size_t largest_message(NetKind kind) noexcept;
inline constexpr std::size_t kMostCopy = std::size_t{4} << 20U;  // a copy of the game, before it is made smaller

using NetBytes = Expected<net::Bytes, std::string>;
template <class T>
using NetRead = Expected<T, std::string>;

// The first message of both sides. Its beginning never changes, whatever the version.
struct Hello {
    std::uint16_t form = kNetForm;
    std::string version{}, build{};
    friend bool operator==(const Hello&, const Hello&) = default;
};
[[nodiscard]] Hello own_hello(const GameList& list);
[[nodiscard]] NetBytes write_hello(const Hello& hello);
[[nodiscard]] NetRead<Hello> read_hello(std::span<const std::uint8_t> bytes);

[[nodiscard]] NetBytes write_list(const GameList& list);
[[nodiscard]] NetRead<GameList> read_list(std::span<const std::uint8_t> bytes);

// Where the game stands, to everybody when it changes.
struct TurnWord {
    // Another number, another game: loaded, begun, or the host's program was started anew. What came for the one before
    // is not to be read any more.
    std::uint32_t game = 0;
    std::uint32_t stardate = 0;              // x 10
    bool running = false;                    // the turn is being calculated
    std::vector<std::uint8_t> missing{};     // the empires whose people have not ended their turn
    std::optional<std::uint8_t> playing{};   // the empire whose person sits at the game now
    std::optional<std::uint8_t> asked{};     // the empire whose person the turn waits for, wherever they sit
    std::vector<std::uint8_t> gone{};        // the empires whose person sits elsewhere and has no line now
    std::vector<std::uint8_t> stand_in{};    // the empires that are played at the host for somebody who is gone (S186)
    std::vector<std::uint8_t> fallen{};      // the empires of people that do not exist any more
    std::optional<std::uint32_t> seconds{};  // that are left; nothing = there is no limit (S97, step 7)
    bool over = false;                       // the game has ended, or the deciding computer has left it
    bool gathers = false;                    // the people still gather in the room: nobody plays yet
    // For him alone: the last question of a turn for which his answer counted, 0 = none. Another one that he has
    // answered, and that nobody waits for any more, went on without him.
    std::uint32_t heard = 0;
    friend bool operator==(const TurnWord&, const TurnWord&) = default;
};

// The guest asks for a seat, with the secret he got when he sat down before (zeros: he is new); the host says which
// empire he plays, and the secret with which he can come back.
using SeatSecret = std::array<std::uint8_t, 16>;
inline constexpr std::size_t kMostPlayedTurns = 200;  // the last ones, so that the word stays small
struct SeatWord {
    std::optional<sim::PlayerId> empire{};  // only from the host
    SeatSecret secret{};
    // Only from the host: the turns (stardate x 10) in which somebody there played for this person (S186).
    std::vector<std::uint32_t> played{};
    // Only from the host: where the game stands. It comes with the seat, so that nobody ever goes by what he remembers
    // of the line before.
    std::optional<TurnWord> turn{};
    friend bool operator==(const SeatWord&, const SeatWord&) = default;
};
[[nodiscard]] NetBytes write_seat(const SeatWord& seat);
[[nodiscard]] NetRead<SeatWord> read_seat(std::span<const std::uint8_t> bytes);

// Who sits on a seat of the room, and a seat as everybody sees it.
enum class RoomWho : std::uint8_t { free, host, joining, here, gone };
struct RoomSeat {
    std::uint8_t number = 0;  // of the seat; of the empire when the game is made already
    RoomWho who = RoomWho::free;
    bool chosen = false;  // the fields below count
    std::string name{};
    std::string race{};  // the name somebody gave his own race, "" = that of the picture's people
    std::uint8_t race_picture = 0, banner = 0;
    friend bool operator==(const RoomSeat&, const RoomSeat&) = default;
};
// A game that is made when everybody has chosen: its settings, and the numbers of the race tables that its mods
// have changed (RuleChangeLines).
struct RoomGame {
    sim::NewGameSettings settings{};
    std::vector<std::string> race_changes{};
    friend bool operator==(const RoomGame&, const RoomGame&) = default;
};
// The room while the people gather, to everybody in it when it changes (#2877): who is there and what each has chosen.
// Of a race of one's own only its name and its picture; the picks stay with the computer that decides.
struct RoomWord {
    using Who = RoomWho;
    using Seat = RoomSeat;
    using Game = RoomGame;
    std::vector<Seat> seats{};
    std::uint8_t you = 0;  // the number of his seat
    std::uint8_t computers = 0;
    std::optional<Game> game{};                    // nothing = it is made, and nobody chooses any more
    DataLanguage letters = DataLanguage::english;  // in whose signs the names are
    std::uint32_t heard = 0;                       // his last choice over this line that was looked at, 0 = none ...
    GameToBe::Verdict verdict = GameToBe::Verdict::taken;  // ... and what came of it
    friend bool operator==(const RoomWord&, const RoomWord&) = default;
};
[[nodiscard]] NetBytes write_room(const RoomWord& room);
[[nodiscard]] NetRead<RoomWord> read_room(std::span<const std::uint8_t> bytes);

// A guest's choice of race, name and banner. Whether a game can have it is for the computer that decides.
struct ChoiceWord {
    std::uint32_t number = 0;  // from 1 on, another one for each choice
    NewGameChoices chosen{};
    DataLanguage letters = DataLanguage::english;
};
[[nodiscard]] NetBytes write_choice(const ChoiceWord& choice);
[[nodiscard]] NetRead<ChoiceWord> read_choice(std::span<const std::uint8_t> bytes);

[[nodiscard]] NetKind kind_of(const Request& request) noexcept;
// Lines of his own that do not fit any more go, the oldest messages of his log first.
[[nodiscard]] NetBytes write_request(const Request& request);
// `kind`: that of the message, which decides what the request can be.
[[nodiscard]] NetRead<Request> read_request(std::span<const std::uint8_t> bytes, NetKind kind);

// A copy goes as the bytes that differ from the last copy over the same connection, or from an empty one when that is
// less. Both sides keep the last one; the messages arrive in their order, so both have the same.
struct CopyMemory {
    std::vector<std::uint8_t> last{};
};
// `memory` changes only when the message was written or read.
[[nodiscard]] NetBytes write_answer(const Answer& answer, CopyMemory& memory);
[[nodiscard]] NetRead<Answer> read_answer(std::span<const std::uint8_t> bytes, CopyMemory& memory);

// A question of the turn and its answer. Of the question only what the window of its kind shows.
struct NetQuestion {
    std::uint32_t number = 0;
    TurnQuestion asked{};

    [[nodiscard]] std::uint64_t report_number(std::uint32_t game) const noexcept {
        return (std::uint64_t{game} << 32U) | number;
    }
};
// The news of somebody's turn as the save keeps them (saved_seats.hpp): the form they have in an answer. A sentence of
// this computer among the boxes stays out, as it does there.
[[nodiscard]] NetBytes write_news(const SeatNews& news);
[[nodiscard]] NetRead<SeatNews> read_news(std::span<const std::uint8_t> bytes);
[[nodiscard]] NetBytes write_question(const NetQuestion& question, CopyMemory& memory);
[[nodiscard]] NetRead<NetQuestion> read_question(std::span<const std::uint8_t> bytes, CopyMemory& memory);
struct NetReply {
    std::uint32_t number = 0;
    std::pair<int, int> answer{-1, -1};
    friend bool operator==(const NetReply&, const NetReply&) = default;
};
[[nodiscard]] NetBytes write_reply(const NetReply& reply);
[[nodiscard]] NetRead<NetReply> read_reply(std::span<const std::uint8_t> bytes);

// Who sits down next: the first in the row who has not ended the turn and is not gone, and the first of all when
// everybody is gone. Nothing while somebody sits at the game or the turn runs.
[[nodiscard]] std::optional<std::uint8_t> next_in_row(const TurnWord& turn);
[[nodiscard]] NetBytes write_turn(const TurnWord& turn);
[[nodiscard]] NetRead<TurnWord> read_turn(std::span<const std::uint8_t> bytes);

}  // namespace openmoo2::app
