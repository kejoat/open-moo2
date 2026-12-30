// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two sides of a game with code words, each a net::Connector over another one (#2457, network-library.md section
// 4). Every seat has a word of its own, so nobody who has one can stand between two others or take their seats. A word
// is good for the first proof; after that both programs keep a random secret of the seat.
//
// WordHost keeps the lines that have proved nothing yet to itself and gives only proven ones on. It limits what a
// stranger can do: the places and the time without a proof, the wrong words of an address and those for a word in all.
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "code_word.hpp"

namespace trial {

class WordHost final : public openmoo2::net::Connector {
public:
    static constexpr std::size_t kMostUnproven = 64;          // when one more comes, one of them goes, any one
    static constexpr std::size_t kMostUnprovenOfAddress = 2;  // when one more comes, a silent one of them goes
    static constexpr int kWrongOfAddress = 5;                 // then no word is heard from there ...
    static constexpr Millis kWrongTime = 10 * 60 * 1000;      // ... for so long after the last one
    // A word never changes by itself, or a stranger could spoil the word an honest guest has just heard. One offer is
    // one word with so many wrong tries in all (1 in 2.3 million for a stranger), then the offer is closed.
    static constexpr int kWrongOfWord = 2000;
    static constexpr int kWarnFrom = 20;  // wrong tries from which the page says that somebody is guessing
    static constexpr std::size_t kMostAddresses = 256;  // that are remembered
    using Address = std::function<std::string(const openmoo2::net::Connection&)>;

    // `address`: where a line comes from; for IPv6 the half that names the home, because the rest costs nothing.
    WordHost(openmoo2::net::Connector& below, ProvenConnection::Clock clock, Address address,
             ProvenConnection::Grow grow = {});
    ~WordHost() override;

    // The seat waits for a new person: a new word. An older word and the secret of the seat end. Empty when libsodium
    // does not start.
    std::string offer(int seat);
    // The person of an earlier run may come back with the secret. False: it can be none (Known::seat_secret), or
    // another seat has it; then the seat stays as it was.
    [[nodiscard]] bool keep(int seat, const Known& secret);
    void take_back(int seat);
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
    [[nodiscard]] static std::optional<int> seat_of(const openmoo2::net::Connection& line);

    openmoo2::Expected<std::string, std::string> listen() override;
    void stop_listening() override;
    std::unique_ptr<openmoo2::net::Connection> accept() override;
    std::unique_ptr<openmoo2::net::Connection> connect(const std::string& place) override;  // null: a host calls nobody

private:
    struct Seat {
        std::optional<Known> word{}, secret{};
        int wrong = 0;  // tries of its word
        bool closed = false;
    };
    struct Visitor;
    struct Wrong {
        int times = 0;
        Millis last = 0;
    };
    [[nodiscard]] std::optional<Known> find(const Name& name) const;
    [[nodiscard]] std::optional<int> seat_with(const Known& known) const;
    void count_wrong(const std::string& address, const Known& used);
    [[nodiscard]] bool shut_out(const std::string& address);
    [[nodiscard]] std::optional<Known> new_word() const;
    void let_visitors_in();
    // Sends one away who has proved nothing and may be anybody; of this address, or of all. False: there is none.
    [[nodiscard]] bool make_room(const std::string* address);
    [[nodiscard]] std::unique_ptr<openmoo2::net::Connection> give_on(Visitor& visitor);

    openmoo2::net::Connector& below_;
    ProvenConnection::Clock clock_;
    Address address_;
    ProvenConnection::Grow grow_;
    std::map<int, Seat> seats_{};
    std::map<std::string, Wrong> wrong_{};
    std::vector<std::unique_ptr<Visitor>> visitors_{};  // the oldest first
};

class WordGuest final : public openmoo2::net::Connector {
public:
    WordGuest(openmoo2::net::Connector& below, ProvenConnection::Clock clock, ProvenConnection::Grow grow = {});

    // What the person has typed; false = that is no code word, and nothing is asked of the host.
    [[nodiscard]] bool use(std::string_view typed);
    // The secret of an earlier run; false = it can be none (Known::seat_secret).
    [[nodiscard]] bool use(const Known& secret);
    // Null after a wrong word or another version, until use() is called again: a program that tries again by itself
    // must not go on guessing. A guest has one line: an older one ends here.
    std::unique_ptr<openmoo2::net::Connection> connect(const std::string& place) override;
    // Somebody who comes back with the secret of his seat has typed nothing: after a refusal the page offers this
    // instead of a word. The secret stays. False: he has none.
    [[nodiscard]] bool try_again();
    // Why the last line has ended, for the sentence on the page.
    [[nodiscard]] End why() const noexcept { return told_->why; }
    // Once he is in: what to keep for the next run.
    [[nodiscard]] std::optional<Known> secret() const;

    openmoo2::Expected<std::string, std::string> listen() override;  // an error: a guest does not listen
    void stop_listening() override {}
    std::unique_ptr<openmoo2::net::Connection> accept() override { return nullptr; }

private:
    class Watched;  // a connection that says how it went
    struct Told {
        std::optional<Known> known{};
        End why = End::no;
        Watched* line = nullptr;  // the newest one, while it lives
    };
    void start_with(const Known& known);
    openmoo2::net::Connector& below_;
    ProvenConnection::Clock clock_;
    ProvenConnection::Grow grow_;
    std::shared_ptr<Told> told_ = std::make_shared<Told>();
};

}  // namespace trial
