// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Whole messages over a Connection (docs/design/network-messages.md section 2): each arrives once, whole and in its
// order, or the connection ends with a reason. A message is cut into pieces that fit a packet; the other side puts
// them together, checks the sum and says which pieces it still misses. One message at a time is on its way in each
// direction, the others wait.
//
// Everything that arrives may come from a stranger: what kinds of messages may come at this moment and how large each
// may be says the owner, memory is taken only for bytes that are there, and the first packet that breaks the rules ends
// the connection. Nothing here waits or reads a clock.
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/net/connection.hpp"
#include "openmoo2/net/wire.hpp"

namespace openmoo2::net {

// Why a connection has ended. The numbers go over the line: new ones at the end.
enum class Ended : std::uint8_t {
    no,              // it lives
    left,            // the other one said goodbye, or a number this program does not know
    cut,             // the line broke
    silent,          // no sign of life for too long
    broken_packet,   // a packet that is none
    broken_message,  // the pieces give another message than was announced, or it cannot be read
    too_large,       // a message larger than its kind may be
    unexpected,      // a message that may not come now
    too_much,        // more than this program is ready to keep or to send again
    other_version,   // another program (S51)
    other_parts,     // other rules, mods or another campaign (S51)
    no_seat,         // no place is free, or the secret is not right
    replaced,        // the same person has come back over another connection
    full,            // too many strangers are at the door
    other_game,      // another game is open there now, in which he has no seat
    wrong_code,      // the code is not right, or the line broke while it was checked (word_door.hpp)
    locked_out,      // too many wrong codes came from here
};
inline constexpr Ended kLastEnded = Ended::locked_out;
[[nodiscard]] std::string_view to_string(Ended why) noexcept;  // for the log and tests

struct Message {
    std::uint8_t kind = 0;
    Bytes bytes{};
};

class Channel {
public:
    // The largest size of a message of this kind that may come now; nothing = none may come.
    using Largest = std::function<std::optional<std::size_t>(std::uint8_t kind)>;

    // No kind of message may be larger, whatever `Largest` says.
    static constexpr std::size_t kMostBytes = std::size_t{8} << 20U;
    // The least bytes of a piece that is not the last one: many tiny ones would cost more than they bring.
    static constexpr std::size_t kLeastPiece = 256;
    static constexpr std::size_t kMostMissing = 64;  // pieces that are asked for at once
    static constexpr std::size_t kMostWaiting = 32;  // messages that wait to be sent
    static constexpr int kMostPackets = 256;         // that are read in one poll()
    static constexpr Millis kAgainAfter = 500;       // no word about the pieces: the last one goes again, then ...
    static constexpr Millis kAgainAtMost = 4000;     // ... after twice the time each time, up to this
    static constexpr Millis kAliveEvery = 2000;      // a sign of life when there is nothing to say
    static constexpr Millis kSilentAfter = 15000;    // without any packet: ended
    static constexpr Millis kLastWords = 3000;       // finish() waits at most so long for what is under way

    Channel(std::unique_ptr<Connection> line, Largest largest, Millis now);

    // Puts a message into the row. One larger than kMostBytes, or more than kMostWaiting, ends the connection.
    void send(std::uint8_t kind, Bytes bytes, Millis now);
    // Does what is due (sends, asks again, notices silence) and gives the next message that has arrived. The owner
    // asks until there is none; between two messages he may change what `Largest` says.
    [[nodiscard]] std::optional<Message> poll(Millis now);

    // Ends it now, and tells the other side why (as far as the packet arrives).
    void end(Ended why, std::string detail = {});
    // The same as soon as everything sent before has arrived. Nothing is received any more.
    void finish(Ended why, Millis now, std::string detail = {});

    // `no` while it lives; also after finish() until it is over.
    [[nodiscard]] Ended ended() const noexcept { return ended_; }
    [[nodiscard]] bool finishing() const noexcept { return finishing_ != Ended::no; }
    // The reason came from the other side.
    [[nodiscard]] bool told() const noexcept { return told_; }
    // Values for the log, in our own words.
    [[nodiscard]] const std::string& detail() const noexcept { return detail_; }
    // How many places of pieces it has looked at to say what is missing, 64 in one look: for the tests, which count
    // work and no time.
    [[nodiscard]] std::uint64_t looks() const noexcept { return looks_; }
    // Everything sent has arrived.
    [[nodiscard]] bool all_arrived() const noexcept { return !out_ && waiting_.empty(); }
    // The number of the message given to send() last, and whether the one with a number has arrived. Also when the
    // line has ended meanwhile.
    [[nodiscard]] std::uint32_t last_sent() const noexcept {
        return out_number_ - (out_ ? 0U : 1U) + static_cast<std::uint32_t>(waiting_.size());
    }
    [[nodiscard]] bool arrived(std::uint32_t number) const noexcept { return number < out_number_; }

private:
    // The message on its way out.
    struct Outgoing {
        std::uint8_t kind = 0;
        Bytes bytes{};
        std::array<std::uint8_t, 8> sum{};
        std::size_t piece = 0;    // bytes of each piece but the last one
        std::uint32_t count = 0;  // pieces
        std::uint32_t round = 0;  // of sending; an answer to an older one is late and does not count
        bool answered = false;    // this round
        std::size_t budget = 0;   // bytes that may still be sent for it
        std::uint32_t last = 0;   // the last piece of this round, the one that asks for an answer
        Millis again_at = 0, wait = 0;
    };
    // The message that is being put together.
    struct Incoming {
        std::uint8_t kind = 0;
        std::uint32_t size = 0, piece = 0, count = 0;
        std::array<std::uint8_t, 8> sum{};
        std::map<std::uint32_t, Bytes> pieces{};
        std::vector<std::uint64_t> there{};  // a bit for each piece, at most 4 KiB
        std::uint32_t whole_up_to = 0;       // the pieces before it are all there
        std::size_t budget = 0;              // bytes that may still come for it
        [[nodiscard]] bool has(std::uint32_t place) const { return ((there[place / 64] >> (place % 64)) & 1U) != 0; }
    };

    void packet(const Bytes& data);
    void take_piece(WireReader& in);
    void take_word(WireReader& in);
    void put_together();
    [[nodiscard]] std::vector<std::uint32_t> missing_pieces();
    // The missing pieces of the message on its way in; none and `whole` = it has arrived.
    void answer(std::uint32_t number, std::uint32_t round, bool whole);
    void start_next(Millis now);
    void send_pieces(std::span<const std::uint32_t> pieces, Millis now);
    void send_packet(WireWriter& out);

    std::unique_ptr<Connection> line_;
    Largest largest_;
    std::deque<Message> waiting_{};
    std::optional<Outgoing> out_{};
    std::uint32_t out_number_ = 1;  // of the message on its way out, or of the next one
    std::optional<Incoming> in_{};
    std::uint32_t in_number_ = 1;  // of the message on its way in
    std::optional<Message> arrived_{};
    std::uint64_t looks_ = 0;
    Millis now_ = 0, heard_ = 0, said_ = 0;
    Ended ended_ = Ended::no, finishing_ = Ended::no;
    Millis finish_by_ = 0;
    bool told_ = false;
    std::string detail_{};
};

}  // namespace openmoo2::net
