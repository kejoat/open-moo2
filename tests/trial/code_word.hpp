// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Two people who know the same short code word prove it to each other, and nobody between them can read or change what
// they say (#2457, docs/design/network-library.md section 4). The word becomes a common key by CPace
// (draft-irtf-cfrg-cpace-21: ristretto255, SHA-512, initiator and responder), both sides show that they have it, and
// then libsodium's secret stream seals every packet. Only functions of libsodium are put together. A trial.
//
// The line below has to bring every packet once and in its order, as the library's reliable messages do: a packet that
// is lost, doubled or late ends it. Who may try, how often, and which word belongs to which seat: word_door.hpp.
#include <sodium.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/net/connection.hpp"

namespace trial {

using openmoo2::net::Millis;
using Point = std::array<std::uint8_t, 32>;
using Scalar = std::array<std::uint8_t, 32>;
using Hash = std::array<std::uint8_t, 64>;
using Data = std::span<const std::uint8_t>;

// Bytes that are wiped when they are no longer needed, so that a crash report does not hold them.
template <class T>
struct Secret {
    T value{};
    Secret() = default;
    Secret(const Secret&) = default;
    Secret& operator=(const Secret&) = default;
    ~Secret() { sodium_memzero(&value, sizeof(value)); }
};

[[nodiscard]] Data data_of(std::string_view text) noexcept;

// The steps of CPace. `cpace_multiply` is false for a point that is none, and for the neutral one as a result.
void cpace_generator(Point& out, Data word, Data channel, Data session);
[[nodiscard]] bool cpace_multiply(Point& out, const Scalar& secret, const Point& point);
struct Share {
    Point point{};
    std::string_view who{};  // the associated data of the draft
};
void cpace_key(Hash& out, Data session, const Point& common, const Share& caller, const Share& called);

// Whether this computer can take part: libsodium starts, and the processor has what the network library needs of it
// (AES, PCLMUL, AVX). To be asked before the pages to open and to join a game.
[[nodiscard]] bool can_take_part();

// ---- what somebody proves that he knows ----

using Name = std::array<std::uint8_t, 8>;  // goes over the line open: which word or secret is meant

// A code word, or the secret of a seat that follows it.
struct Known {
    Name name{};
    Secret<std::array<std::uint8_t, 32>> secret{};
    std::size_t size = 0;  // of the secret: 8 letters or 32 bytes
    [[nodiscard]] Data data() const noexcept { return Data{secret.value}.first(size); }
    [[nodiscard]] bool word() const noexcept { return size == 8; }
    [[nodiscard]] bool same(const Known& other) const noexcept;
    // Whether it can be the secret of a seat. To be asked of everything that comes out of a file: one full of zeros
    // after a power cut would be a secret that everybody knows.
    [[nodiscard]] bool seat_secret() const noexcept;
};

// Eight letters without I and O, made at random. The first one is no secret: it tells the seats apart, so none of
// `taken` is used for it. The other seven are one of 4.6 billion.
inline constexpr std::string_view kLetters = "ABCDEFGHJKLMNPQRSTUVWXYZ";
inline constexpr std::size_t kWordLetters = 8;
[[nodiscard]] std::string make_word(std::string_view taken);
// What a person has typed: small letters, blanks and dashes are all right. Nothing = that is no code word.
[[nodiscard]] std::optional<Known> known_from_word(std::string_view typed);

// ---- the connection ----

// Why it has ended, for the sentence the person reads.
enum class End : std::uint8_t {
    no,
    cut,            // the line broke
    wrong_word,     // the other one has another word. The caller says it for every end after he has shown his proof of
                    // a word and before he has seen the other one's
    other_version,  // of this layer
    busy,           // too many strangers, or too many wrong words from this address
    silent,         // no proof in time
    broken,         // a packet that is none, or that somebody has changed
};
inline constexpr End kLastEnd = End::broken;

inline constexpr std::uint8_t kWordVersion = 1;
inline constexpr std::size_t kLargestProof = 1024;  // bytes of a packet before the proof is there
inline constexpr Millis kAnswerTime = 15000;        // the caller waits so long for the other program's greeting ...
inline constexpr Millis kFirstTime = 5000;          // ... which waits so long for his first packet
inline constexpr Millis kProofTime = 10000;         // for the whole proof, from the greeting on

class ProvenConnection final : public openmoo2::net::Connection {
public:
    using Line = std::unique_ptr<openmoo2::net::Connection>;  // never null
    using Clock = std::function<Millis()>;
    using Find = std::function<std::optional<Known>(const Name&)>;
    // The other one has shown his proof: from now on the line below may take large packets.
    using Grow = std::function<void(openmoo2::net::Connection&)>;

    // The one who calls and knows something.
    ProvenConnection(Line line, const Known& known, Clock clock, Grow grow = {});
    // The one who is called: `find` gives what belongs to a name at this moment; it may refuse() instead.
    ProvenConnection(Line line, Find find, Clock clock, Grow grow = {});

    void send(std::span<const std::uint8_t> packet) override;
    std::optional<std::vector<std::uint8_t>> receive() override;
    std::size_t largest_packet() const noexcept override;
    bool open() const noexcept override;
    void close() override;

    // Goes on with the proof; receive() does it as well.
    void work();
    // The other one has shown that he knows it. For the one who is called that is one step before proven().
    [[nodiscard]] bool agreed() const noexcept { return agreed_; }
    // At the one who is called: the other one has named the secret of a seat. The name goes over the line openly; only
    // the proof says that he has it.
    [[nodiscard]] bool comes_back() const noexcept { return !calls_ && found_ && known_.size > kWordLetters; }
    // Both know it of each other.
    [[nodiscard]] bool proven() const noexcept { return proven_; }
    [[nodiscard]] End why() const noexcept { return end_; }
    [[nodiscard]] const Known& used() const noexcept { return known_; }
    // After the proof with a word: the random secret of the seat, which takes the place of the word. Both have it.
    [[nodiscard]] const Known& follows() const noexcept { return follows_; }
    // Tells the other one why, and ends it.
    void refuse(End why);

private:
    using Packet = std::vector<std::uint8_t>;
    using Stream = Secret<crypto_secretstream_xchacha20poly1305_state>;  // one direction
    void take(Data packet);
    void take_greeting(Data body);
    void take_first(Data body);
    void take_second(Data body);
    void take_caller_proof(Data body);
    void take_called_proof(Data body);
    void take_got(Data body);
    [[nodiscard]] bool make_own();
    [[nodiscard]] bool agree(const Point& his);
    void say(std::uint8_t kind, std::initializer_list<Data> parts);
    [[nodiscard]] Packet sealed(std::uint8_t kind, Data packet);
    [[nodiscard]] std::optional<Packet> opened(Data packet);
    void end(End why);
    void send_waiting();

    Line line_;
    Clock clock_;
    Find find_{};
    Grow grow_;
    bool calls_;
    bool found_ = true;  // the one who is called has something of that name
    Known known_{}, follows_{};
    std::uint8_t due_ = 0;                    // which packet of the proof comes next
    Millis begun_ = 0;                        // with the greeting; before that the caller's line is still being made
    std::array<std::uint8_t, 32> session_{};  // half of it from each side
    Secret<Scalar> own_secret_{};
    Point own_{};
    Hash his_proof_{}, own_proof_{};
    Secret<std::array<std::uint8_t, 32>> key_out_{}, key_in_{};
    Stream out_{}, in_{};
    std::vector<Packet> waiting_{};  // until the proof is there
    bool agreed_ = false, proven_ = false;
    End end_ = End::no;
};

}  // namespace trial
