// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whole messages over a line that loses, doubles and mixes packets (channel.hpp).
//
// A packet begins with its kind:
//   piece    number of the message, its kind, round, "answer please", place, bytes of a piece, of the whole, sum, data
//   word     number of the message, round, whole or not, the places of the pieces that are missing
//   alive    nothing else
//   goodbye  the reason
#include "openmoo2/net/channel.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <utility>

#include "openmoo2/core/sha256.hpp"

namespace openmoo2::net {
namespace {

enum class Packet : std::uint8_t { piece, word, alive, goodbye };

// What stands in a packet before the bytes of a piece: kind, number, kind of message, round, flag, place, bytes of a
// piece, of the whole, sum, length of the data.
constexpr std::size_t kPieceHead = 1 + 4 + 1 + 4 + 1 + 4 + 4 + 4 + 8 + 4;
static_assert(kSmallestPacket >= kPieceHead + Channel::kLeastPiece);
// As much of a message goes out at once; the other side then says what it misses.
constexpr std::size_t kBytesAtOnce = std::size_t{256} << 10U;
std::size_t pieces_at_once(std::size_t piece) {
    return std::clamp<std::size_t>(kBytesAtOnce / piece, 1, Channel::kMostMissing);
}

// So many bytes are sent for one message. A line that loses nearly everything, or somebody who asks for the same pieces
// for ever, comes to an end. The other side takes twice as many, because a line can double packets.
constexpr std::size_t most_sent(std::size_t size) {
    return 16 * size + (std::size_t{64} << 10U);
}

using Sum = std::array<std::uint8_t, 8>;

// The first bytes of the SHA-256: a check for damage, not for who has sent it.
Sum sum_of(std::span<const std::uint8_t> data) {
    Sha256 sha;
    sha.update(data);
    const Sha256Digest whole = sha.finish();
    Sum out{};
    std::copy_n(whole.begin(), out.size(), out.begin());
    return out;
}

std::uint32_t pieces_of(std::size_t size, std::size_t piece) {
    return size == 0 ? 1U : static_cast<std::uint32_t>((size + piece - 1) / piece);
}

// The bytes of piece `place`.
std::size_t piece_size(std::size_t size, std::size_t piece, std::uint32_t place) {
    const std::size_t at = std::size_t{place} * piece;
    return std::min(piece, size - std::min(size, at));
}

}  // namespace

std::string_view to_string(Ended why) noexcept {
    switch (why) {
        case Ended::no:
            return "open";
        case Ended::left:
            return "goodbye";
        case Ended::cut:
            return "line cut";
        case Ended::silent:
            return "no sign of life";
        case Ended::broken_packet:
            return "broken packet";
        case Ended::broken_message:
            return "broken message";
        case Ended::too_large:
            return "message too large";
        case Ended::unexpected:
            return "message at the wrong time";
        case Ended::too_much:
            return "too much";
        case Ended::other_version:
            return "another version";
        case Ended::other_parts:
            return "other rules, mods or campaign";
        case Ended::no_seat:
            return "no seat";
        case Ended::replaced:
            return "came back over another connection";
        case Ended::full:
            return "too many connections";
        case Ended::locked_out:
            return "too many wrong codes from here";
        case Ended::wrong_code:
            return "wrong code, or a line that broke at the proof";
        case Ended::other_game:
            return "another game was loaded";
    }
    return "unknown";
}

Channel::Channel(std::unique_ptr<Connection> line, Largest largest, Millis now)
    : line_(std::move(line)), largest_(std::move(largest)), now_(now), heard_(now), said_(now) {
    if (!line_ || line_->largest_packet() < kSmallestPacket) {
        end(Ended::cut, "no line, or one with packets that are too small");
    }
}

// ---- the end ----

void Channel::end(Ended why, std::string detail) {
    if (ended_ != Ended::no) {
        return;
    }
    if (line_ && line_->open()) {
        WireWriter out;
        out.choice(Packet::goodbye, Packet::goodbye, "packet");
        out.choice(why, kLastEnded, "reason");
        send_packet(out);
        line_->close();
    }
    ended_ = why;
    detail_ = std::move(detail);
    waiting_.clear();
    out_.reset();
    in_.reset();
    arrived_.reset();
}

void Channel::finish(Ended why, Millis now, std::string detail) {
    if (ended_ != Ended::no || finishing_ != Ended::no) {
        return;
    }
    finishing_ = why;
    finish_by_ = now + kLastWords;
    detail_ = std::move(detail);
}

// ---- sending ----

void Channel::send_packet(WireWriter& out) {
    const Bytes data = out.take();
    line_->send(data);
    said_ = now_;
}

void Channel::send(std::uint8_t kind, Bytes bytes, Millis now) {
    if (ended_ != Ended::no || finishing_ != Ended::no) {
        return;
    }
    now_ = std::max(now_, now);
    if (bytes.size() > kMostBytes || waiting_.size() >= kMostWaiting) {
        end(Ended::too_much, std::format("a message of {} bytes and kind {} with {} waiting before it", bytes.size(),
                                         kind, waiting_.size()));
        return;
    }
    waiting_.push_back({.kind = kind, .bytes = std::move(bytes)});
    start_next(now_);
}

// The next message of the row goes out: its first pieces.
void Channel::start_next(Millis now) {
    if (out_ || waiting_.empty()) {
        return;
    }
    Message next = std::move(waiting_.front());
    waiting_.pop_front();
    Outgoing o{.kind = next.kind, .bytes = std::move(next.bytes)};
    o.sum = sum_of(o.bytes);
    o.piece = line_->largest_packet() - kPieceHead;
    o.count = pieces_of(o.bytes.size(), o.piece);
    o.budget = most_sent(o.bytes.size());
    out_ = std::move(o);
    std::vector<std::uint32_t> first;
    for (std::uint32_t n = 0; n < out_->count && n < pieces_at_once(out_->piece); ++n) {
        first.push_back(n);
    }
    out_->wait = kAgainAfter;
    send_pieces(first, now);
}

// Sends these pieces as a new round; the last one asks for an answer.
void Channel::send_pieces(std::span<const std::uint32_t> pieces, Millis now) {
    Outgoing& o = *out_;
    ++o.round;
    o.answered = false;
    o.last = pieces.back();
    o.again_at = now + o.wait;
    for (std::size_t n = 0; n < pieces.size(); ++n) {
        const std::size_t size = piece_size(o.bytes.size(), o.piece, pieces[n]);
        if (size + kPieceHead > o.budget) {
            end(Ended::too_much,
                std::format("message {} of {} bytes does not get through", out_number_, o.bytes.size()));
            return;
        }
        o.budget -= size + kPieceHead;
        WireWriter out;
        out.choice(Packet::piece, Packet::goodbye, "packet");
        out.whole(out_number_, "number");
        out.whole(o.kind, "kind");
        out.whole(o.round, "round");
        out.flag(n + 1 == pieces.size(), "answer");
        out.whole(pieces[n], "place");
        out.whole(static_cast<std::uint32_t>(o.piece), "bytes of a piece");
        out.whole(static_cast<std::uint32_t>(o.bytes.size()), "bytes");
        out.block(o.sum, "sum");
        out.bytes(std::span<const std::uint8_t>{o.bytes}.subspan(std::size_t{pieces[n]} * o.piece, size), o.piece,
                  "piece");
        send_packet(out);
    }
}

// The first pieces that have not arrived yet, 64 places in one look.
std::vector<std::uint32_t> Channel::missing_pieces() {
    std::vector<std::uint32_t> out;
    for (std::size_t w = in_->whole_up_to / 64; w < in_->there.size(); ++w) {
        ++looks_;
        for (std::uint64_t open = ~in_->there[w]; open != 0; open &= open - 1) {
            const auto place = static_cast<std::uint32_t>(w * 64 + static_cast<std::size_t>(std::countr_zero(open)));
            if (place >= in_->count || out.size() == kMostMissing) {
                return out;
            }
            out.push_back(place);
        }
    }
    return out;
}

// What of message `number` has arrived here.
void Channel::answer(std::uint32_t number, std::uint32_t round, bool whole) {
    const std::vector<std::uint32_t> missing = !whole && in_ ? missing_pieces() : std::vector<std::uint32_t>{};
    WireWriter out;
    out.choice(Packet::word, Packet::goodbye, "packet");
    out.whole(number, "number");
    out.whole(round, "round");
    out.flag(whole, "whole");
    out.list(missing, kMostMissing, "missing", [](WireWriter& w, std::uint32_t n) { w.whole(n, "place"); });
    send_packet(out);
}

// ---- receiving ----

std::optional<Message> Channel::poll(Millis now) {
    now_ = std::max(now_, now);
    if (ended_ != Ended::no) {
        return std::nullopt;
    }
    bool read_all = false;
    for (int n = 0; n < kMostPackets && ended_ == Ended::no && !arrived_; ++n) {
        const auto data = line_->receive();
        if (!data) {
            read_all = true;
            break;
        }
        packet(*data);
    }
    if (ended_ != Ended::no) {
        return std::nullopt;
    }
    // Whoever closes a line says why just before: that still has to be read.
    if (read_all && !line_->open()) {
        end(finishing_ != Ended::no ? finishing_ : Ended::cut, detail_);
        return std::nullopt;
    }
    if (now_ - heard_ >= kSilentAfter) {
        end(Ended::silent, std::format("nothing for {} ms", now_ - heard_));
        return std::nullopt;
    }
    if (finishing_ != Ended::no && (all_arrived() || now_ >= finish_by_)) {
        end(finishing_, detail_);
        return std::nullopt;
    }
    if (out_ && now_ >= out_->again_at) {
        out_->wait = std::min(2 * out_->wait, kAgainAtMost);
        const std::array<std::uint32_t, 1> last{out_->last};
        send_pieces(last, now_);
    }
    if (ended_ == Ended::no && now_ - said_ >= kAliveEvery) {
        WireWriter out;
        out.choice(Packet::alive, Packet::goodbye, "packet");
        send_packet(out);
    }
    return std::exchange(arrived_, std::nullopt);
}

void Channel::packet(const Bytes& data) {
    if (data.size() > line_->largest_packet()) {
        end(Ended::broken_packet, std::format("a packet of {} bytes", data.size()));
        return;
    }
    WireReader in(data);
    Packet kind = Packet::alive;
    in.choice(kind, Packet::goodbye, "packet");
    if (in.ok()) {
        switch (kind) {
            case Packet::piece:
                take_piece(in);
                break;
            case Packet::word:
                take_word(in);
                break;
            case Packet::alive:
                in.end();
                break;
            case Packet::goodbye: {
                std::uint8_t why = 0;
                in.whole(why, "reason");
                in.end();
                if (in.ok()) {
                    line_->close();
                    ended_ =
                        why == 0 || why > static_cast<std::uint8_t>(kLastEnded) ? Ended::left : static_cast<Ended>(why);
                    told_ = true;
                    out_.reset();
                    in_.reset();
                    waiting_.clear();
                    return;
                }
                break;
            }
        }
    }
    if (!in.ok() && ended_ == Ended::no) {
        end(Ended::broken_packet, in.fault());
    }
    heard_ = now_;
}

void Channel::take_piece(WireReader& in) {
    std::uint32_t number = 0, round = 0, place = 0;
    bool wants_answer = false;
    Incoming head;
    Bytes data;
    in.whole(number, 1, 0xFFFF'FFFF, "number");
    in.whole(head.kind, "kind");
    in.whole(round, "round");
    in.flag(wants_answer, "answer");
    in.whole(place, "place");
    in.whole(head.piece, 1, 0x7FFF'FFFF, "bytes of a piece");
    in.whole(head.size, 0, kMostBytes, "bytes");
    in.block(head.sum, "sum");
    in.bytes(data, line_->largest_packet(), "piece");
    in.end();
    if (!in.ok()) {
        return;
    }
    if (number < in_number_) {  // it came late or twice, or the word that it is here was lost
        if (wants_answer && number + 1 == in_number_) {
            answer(number, round, true);
        }
        return;
    }
    // The next one goes out only when this one has arrived.
    if (number > in_number_) {
        end(Ended::unexpected, std::format("message {} before number {}", number, in_number_));
        return;
    }
    if (finishing_ != Ended::no) {
        return;
    }
    if (!in_) {
        const auto most = largest_ ? largest_(head.kind) : std::nullopt;
        if (!most) {
            end(Ended::unexpected, std::format("a message of kind {}", head.kind));
            return;
        }
        if (head.size > *most) {
            end(Ended::too_large,
                std::format("a message of kind {} with {} bytes, at most {}", head.kind, head.size, *most));
            return;
        }
        if (head.size > head.piece && head.piece < kLeastPiece) {
            end(Ended::broken_packet, std::format("pieces of {} bytes", head.piece));
            return;
        }
        head.count = pieces_of(head.size, head.piece);
        head.there.assign((head.count + 63) / 64, 0);
        head.budget = 2 * most_sent(head.size);
        in_ = std::move(head);
    } else if (in_->kind != head.kind || in_->size != head.size || in_->piece != head.piece || in_->sum != head.sum) {
        end(Ended::broken_packet, std::format("a piece of another message with number {}", number));
        return;
    }
    if (place >= in_->count || data.size() != piece_size(in_->size, in_->piece, place)) {
        end(Ended::broken_packet, std::format("piece {} of {} with {} bytes", place, in_->count, data.size()));
        return;
    }
    const std::size_t came = data.size() + kPieceHead;
    if (came > in_->budget) {
        end(Ended::too_much, std::format("message {} of {} bytes does not become whole", number, in_->size));
        return;
    }
    in_->budget -= came;
    if (!in_->has(place)) {
        in_->there[place / 64] |= std::uint64_t{1} << (place % 64);
        in_->pieces.emplace(place, std::move(data));
    }
    while (in_->whole_up_to < in_->count && in_->has(in_->whole_up_to)) {
        ++in_->whole_up_to;
    }
    if (in_->whole_up_to == in_->count) {
        put_together();
        if (ended_ == Ended::no) {
            answer(number, round, true);
        }
    } else if (wants_answer) {
        answer(number, round, false);
    }
}

// All pieces are here.
void Channel::put_together() {
    Message whole{.kind = in_->kind};
    whole.bytes.reserve(in_->size);  // so many bytes are here
    for (const auto& [place, bytes] : in_->pieces) {
        whole.bytes.insert(whole.bytes.end(), bytes.begin(), bytes.end());
    }
    if (sum_of(whole.bytes) != in_->sum) {
        end(Ended::broken_message, std::format("message {} has another sum", in_number_));
        return;
    }
    in_.reset();
    ++in_number_;
    arrived_ = std::move(whole);
}

void Channel::take_word(WireReader& in) {
    std::uint32_t number = 0, round = 0;
    bool whole = false;
    std::vector<std::uint32_t> missing;
    in.whole(number, 1, 0xFFFF'FFFF, "number");
    in.whole(round, "round");
    in.flag(whole, "whole");
    in.list(missing, kMostMissing, "missing", [](WireReader& r, std::uint32_t& n) { r.whole(n, "place"); });
    in.end();
    if (!in.ok()) {
        return;
    }
    if (whole != missing.empty()) {
        in.fail("a word that says nothing");
        return;
    }
    if (number > out_number_ || (number == out_number_ && !out_)) {
        end(Ended::unexpected, std::format("a word about message {}, which was not sent", number));
        return;
    }
    // Late or twice.
    if (number < out_number_ || round < out_->round || (round == out_->round && out_->answered)) {
        if (number == out_number_ && whole && round <= out_->round) {
            out_.reset();
            ++out_number_;
            start_next(now_);
        }
        return;
    }
    std::uint32_t least = 0;
    for (const std::uint32_t n : missing) {
        if (n < least || n >= out_->count) {
            in.fail(std::format("piece {} of {} is missing", n, out_->count));
            return;
        }
        least = n + 1;
    }
    if (round > out_->round) {
        in.fail(std::format("a word about round {}, there were {}", round, out_->round));
        return;
    }
    out_->answered = true;
    if (whole) {
        out_.reset();
        ++out_number_;
        start_next(now_);
        return;
    }
    out_->wait = kAgainAfter;  // the line works
    missing.resize(std::min(missing.size(), pieces_at_once(out_->piece)));
    send_pieces(missing, now_);
}

}  // namespace openmoo2::net
