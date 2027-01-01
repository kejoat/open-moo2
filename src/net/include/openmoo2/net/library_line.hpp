// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A net::Connector over GameNetworkingSockets, the line of network play (S66, #2483, docs/design/network-library.md).
// The library runs a thread of its own; everything here is called by one thread and never waits. Which computers may
// come and may be called says LibraryWay::reach, this one alone if nobody says more (net/address.hpp). Nothing of the
// library shows here.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "openmoo2/net/address.hpp"
#include "openmoo2/net/connection.hpp"
#include "openmoo2/net/word_door.hpp"

namespace openmoo2::net {

// The bad line the library plays on what this program sends, before it leaves: for tests.
struct LineWeather {
    float lost = 0;    // percent
    float twice = 0;   // percent
    float mixed = 0;   // percent that come late, so that others overtake them
    int late = 30;     // by so many ms
    int delay = 0;     // ms for every packet
    float jitter = 0;  // ms on average on top
};

// Starts and ends the library; one for each program, and it outlives every connection.
class LineLibrary {
public:
    explicit LineLibrary(const LineWeather& first = {});
    ~LineLibrary();
    LineLibrary(const LineLibrary&) = delete;
    LineLibrary& operator=(const LineLibrary&) = delete;
    // False when the library did not start: then nothing listens and nobody can be called.
    [[nodiscard]] static bool started() noexcept;
    // To be called in every frame as long as there are lines, or were some: a line that is closed still sends its last
    // words (a goodbye, a refusal), at most for three seconds. accept() and connect() do it, too; the end of the
    // library waits for them.
    static void look_after();
    // How far any line of this program may go at most, whatever its connector is told: for both, who listens and who
    // calls. Nothing = no port is opened and nobody is called. It only ever gets less. A program without a window stays
    // on this computer (NetStart), every test program sets its own limit (tests/net/stay_here.cpp).
    static void limit(std::optional<Reach> most) noexcept;
    // Lines that still do so.
    [[nodiscard]] static std::size_t leaving() noexcept;
    // Another weather from now on.
    static void weather(const LineWeather& now);
};

// What the library says about a connection.
struct LineFacts {
    bool encrypted = false;
    bool knows_the_other = false;  // a certificate it trusts has proved who is there
};

struct LibraryPort;

struct LibraryWay {
    std::uint16_t port = 0;              // where listen() listens
    int cut_after = 0;                   // for tests: every connection breaks after so many packets, 0 = never
    int first_packets = 0;               // bytes that a packet may have until take_large(), 0 = any
    std::uint32_t address = 0x7F000001;  // on which listen() listens: one of this computer, never all of them
    Reach reach = Reach::here;           // how far away somebody may be who comes or who is called
};

class LibraryConnector final : public Connector {
public:
    explicit LibraryConnector(LibraryWay way = {});
    ~LibraryConnector() override;
    LibraryConnector(const LibraryConnector&) = delete;
    LibraryConnector& operator=(const LibraryConnector&) = delete;

    Expected<std::string, std::string> listen() override;
    // Nobody new comes in; whoever is there stays, and listen() lets new ones in again. accept() still has to be
    // called.
    void stop_listening() override;
    std::unique_ptr<Connection> accept() override;
    // From now on the game is open at another address of this computer, and others may come from so far. Who is there
    // stays. When nothing can listen there, the error says why and the old address goes on, if `most` allows it.
    [[nodiscard]] Expected<std::string, std::string> open_at(std::uint32_t address, Reach most);
    // From now on others may come from so far. Whoever waits at the door from farther away goes; a line that accept()
    // has given is for the one who has it (WordHost::only).
    void let_in(Reach most);
    // `place`: numbers only, "127.0.0.1:4000". A name is no place, so nobody is asked for one. Null also for one that
    // is farther away than LibraryWay::reach.
    std::unique_ptr<Connection> connect(const std::string& place) override;

private:
    LibraryWay way_;
    std::shared_ptr<LibraryPort> door_{};  // lives as long as somebody who came through it
};

// Nothing for a connection that is not one of this Connector, or not made yet.
[[nodiscard]] std::optional<LineFacts> facts_of(const Connection& line);
// Where the other end is, without its port.
[[nodiscard]] Origin address_of(const Connection& line);
// From now on this connection takes packets of any size the Connector allows.
void take_large(Connection& line);

}  // namespace openmoo2::net
