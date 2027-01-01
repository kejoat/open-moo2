// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two sides of a game with code words, each a net::Connector over another one (#2457, #2483, network-library.md
// section 4). Every seat has a word of its own, so nobody who has one can stand between two others or take their seats.
// A word is good for the first proof; after that both programs keep a random secret of the seat.
//
// WordHost keeps the lines that have proved nothing yet to itself and gives only proven ones on. It limits what a
// stranger can do: the places and the time without a proof, the wrong words of an address and those for a word in all.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/net/address.hpp"
#include "openmoo2/net/connection.hpp"

namespace openmoo2::net {

using LineClock = std::function<Millis()>;
// The other one has shown his proof: from now on the line below may take large packets.
using LineGrows = std::function<void(Connection&)>;

// Whether this computer can take part: libsodium starts, and the processor has what the network library needs of it
// (AES, PCLMUL, AVX). To be asked before the pages to open and to join a game.
[[nodiscard]] bool can_take_part();

// Bytes that are wiped when they are no longer needed, so that a crash report does not hold them.
void wipe(void* bytes, std::size_t size) noexcept;
template <class T>
struct Secret {
    T value{};
    Secret() = default;
    Secret(const Secret&) = default;
    Secret& operator=(const Secret&) = default;
    ~Secret() { wipe(&value, sizeof(value)); }
};

inline constexpr std::size_t kWordLetters = 8;
inline constexpr std::size_t kLargestProof = 1024;  // bytes of a packet before the proof is there

using KnownName = std::array<std::uint8_t, 8>;  // goes over the line open: which word or secret is meant

// What somebody proves that he knows: a code word, or the secret of a seat that follows it.
struct Known {
    KnownName name{};
    Secret<std::array<std::uint8_t, 32>> secret{};
    std::size_t size = 0;  // of the secret: 8 letters or 32 bytes
    [[nodiscard]] std::span<const std::uint8_t> data() const noexcept {
        return std::span<const std::uint8_t>{secret.value}.first(size);
    }
    [[nodiscard]] bool word() const noexcept { return size == kWordLetters; }
    [[nodiscard]] bool same(const Known& other) const noexcept;
    // Whether it can be the secret of a seat. To be asked of everything that comes out of a file: one full of zeros
    // after a power cut would be a secret that everybody knows.
    [[nodiscard]] bool seat_secret() const noexcept;
    // Also two that are empty. In the same time wherever they differ.
    friend bool operator==(const Known& a, const Known& b) noexcept { return a.size == 0 ? b.size == 0 : a.same(b); }
};

// What a person has typed: eight letters without I and O, as the program makes them. Small letters, blanks and dashes
// are all right. Nothing = that is no code word.
[[nodiscard]] std::optional<Known> known_from_word(std::string_view typed);

// Why a line has ended, for the sentence the person reads.
enum class WordEnd : std::uint8_t {
    no,
    cut,            // the line broke
    wrong_word,     // the other one has another word. The caller says it for every end after he has shown his proof of
                    // a word and before he has seen the other one's
    other_version,  // of this layer
    busy,           // too many wrong words from this address
    silent,         // no proof in time
    broken,         // a packet that is none, or that somebody has changed
    crowd,          // too many strangers at the door
};

// Where a line comes from, twice. `home` counts the waiting places: of an IPv6 address the first half, because the rest
// costs nothing. `device` counts the wrong words. For addresses of a home network it is the whole address: all devices
// there have the same first half, and one of them must not lock out the others. Whoever makes up many of them only gets
// more tries of the 2000 that a word has at all. For every other address it is the home.
struct Origin {
    std::string home{}, device{};
    Reach reach = Reach::others;  // unknown = far away
    Origin() = default;
    Origin(std::string both) : home(both), device(std::move(both)) {}  // NOLINT(google-explicit-constructor)
};
// `address`: the 16 bytes of an IPv6 address, or of an IPv4 address written as one (::ffff:192.0.2.1).
[[nodiscard]] Origin origin_of(std::span<const std::uint8_t, 16> address);

class WordHost final : public Connector {
public:
    static constexpr std::size_t kMostUnproven = 64;      // when one more comes, one of the address with the most goes
    static constexpr int kSureOfSeat = 2;                 // the newest lines that have named a seat's secret do not go
    static constexpr int kWrongOfAddress = 5;             // then no word is heard from there ...
    static constexpr Millis kWrongTime = 10 * 60 * 1000;  // ... for so long after the last one
    // Somebody with seats in several games tries one secret after the other: that is no guessing, and it does not count
    // as a wrong word. So many of an address are heard, because each costs this computer a calculation.
    static constexpr int kWrongSecretsOfAddress = 60;
    // A word never changes by itself, or a stranger could spoil the word an honest guest has just heard. One offer is
    // one word with so many wrong tries in all (1 in 2.3 million for a stranger), then the offer is closed.
    static constexpr int kWrongOfWord = 2000;
    static constexpr int kWarnFrom = 20;  // wrong tries from which the page says that somebody is guessing
    static constexpr std::size_t kMostAddresses = 256;  // that are remembered
    using Address = std::function<Origin(const Connection&)>;

    WordHost(Connector& below, LineClock clock, Address address, LineGrows grow = {});
    ~WordHost() override;

    // The seat waits for a new person: a new word. An older word and the secret of the seat end. Empty when libsodium
    // does not start.
    std::string offer(int seat);
    // The person of an earlier run may come back with the secret. False: it can be none (Known::seat_secret), or
    // another seat has it; then the seat stays as it was.
    [[nodiscard]] bool keep(int seat, const Known& his);
    void take_back(int seat);
    // Whoever is farther away and has proved nothing yet goes. A proven line stays: its person has a seat.
    void only(Reach most);
    // What the page says in the row of the seat.
    enum class Offer : std::uint8_t {
        none,    // not offered
        waits,   // word() is to be read out
        used,    // its person has been in and may come back
        closed,  // too many wrong tries of its word: the host has to offer it again
    };
    [[nodiscard]] Offer offer_of(int seat) const;
    // The word to be read out; nothing = offer_of() says why. It stays the same until then, so a page looks again and
    // again only whether it is still there.
    [[nodiscard]] std::optional<std::string> word(int seat) const;
    // The wrong tries of this offer, for the page (kWarnFrom).
    [[nodiscard]] int wrong_tries(int seat) const;
    // The secret of the seat, once its person is in: to be kept for the next run of the program.
    [[nodiscard]] std::optional<Known> secret(int seat) const;
    // Whose seat a line of accept() has proved.
    [[nodiscard]] static std::optional<int> seat_of(const Connection& line);

    Expected<std::string, std::string> listen() override;
    void stop_listening() override;
    std::unique_ptr<Connection> accept() override;
    std::unique_ptr<Connection> connect(const std::string& place) override;  // null: a host calls nobody

private:
    struct Seat {
        std::optional<Known> word{}, secret{};
        int wrong = 0;  // tries of its word
        bool closed = false;
    };
    struct Visitor;
    struct Wrong {
        int words = 0, secrets = 0;
        Millis last = 0;
    };
    [[nodiscard]] std::optional<Known> find(const KnownName& name) const;
    [[nodiscard]] std::optional<int> seat_with(const Known& known) const;
    void count_wrong(const std::string& device, const Known& used);
    // Whether a name of this kind is heard from there no more, unless it is that of a seat's secret.
    [[nodiscard]] bool shut_out(const std::string& device, const KnownName& name);
    [[nodiscard]] std::optional<Known> new_word() const;
    void let_visitors_in();
    // Sends one away who has proved nothing. False: there is none.
    [[nodiscard]] bool make_room();
    [[nodiscard]] std::unique_ptr<Connection> give_on(Visitor& visitor);

    Connector& below_;
    LineClock clock_;
    Address address_;
    LineGrows grow_;
    std::map<int, Seat> seats_{};
    std::map<std::string, Wrong> wrong_{};
    std::vector<std::unique_ptr<Visitor>> visitors_{};  // the oldest first
};

class WordGuest final : public Connector {
public:
    WordGuest(Connector& below, LineClock clock, LineGrows grow = {});

    // What the person has typed; false = that is no code word, and nothing is asked of the host.
    [[nodiscard]] bool use(std::string_view typed);
    // The secret of an earlier run; false = it can be none (Known::seat_secret).
    [[nodiscard]] bool use(const Known& mine);
    // Null after a wrong word or another version, until use() is called again: a program that tries again by itself
    // must not go on guessing. A guest has one line: an older one ends here.
    std::unique_ptr<Connection> connect(const std::string& place) override;
    // Somebody who comes back with the secret of his seat has typed nothing: after a refusal the page offers this
    // instead of a word. The secret stays. False: he has none.
    [[nodiscard]] bool try_again();
    // Why the last line has ended, for the sentence on the page.
    [[nodiscard]] WordEnd why() const noexcept { return told_->why; }
    // Once he is in: what to keep for the next run.
    [[nodiscard]] std::optional<Known> secret() const;

    Expected<std::string, std::string> listen() override;  // an error: a guest does not listen
    void stop_listening() override {}
    std::unique_ptr<Connection> accept() override { return nullptr; }

private:
    class Watched;  // a connection that says how it went
    struct Told {
        std::optional<Known> known{};
        WordEnd why = WordEnd::no;
        Watched* line = nullptr;  // the newest one, while it lives
    };
    void start_with(const Known& known);
    Connector& below_;
    LineClock clock_;
    LineGrows grow_;
    std::shared_ptr<Told> told_ = std::make_shared<Told>();
};

}  // namespace openmoo2::net
