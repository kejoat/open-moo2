// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A net::Connector over GameNetworkingSockets, the line of network play (S66, #2483, docs/design/network-library.md).
// The library runs a thread of its own; everything here is called by one thread and never waits. It listens on
// 127.0.0.1 only, until the home network opens (network-step-5.md, piece 6). Nothing of the library shows here.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "openmoo2/net/connection.hpp"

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
    std::uint16_t port = 0;  // where listen() listens
    int cut_after = 0;       // for tests: every connection breaks after so many packets, 0 = never
    int first_packets = 0;   // bytes that a packet may have until take_large(), 0 = any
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
    // `place`: numbers only, "127.0.0.1:4000". A name is no place, so nobody is asked for one.
    std::unique_ptr<Connection> connect(const std::string& place) override;

private:
    LibraryWay way_;
    std::shared_ptr<LibraryPort> door_{};  // lives as long as somebody who came through it
};

// Nothing for a connection that is not one of this Connector, or not made yet.
[[nodiscard]] std::optional<LineFacts> facts_of(const Connection& line);
// The address of the other end without its port; of an IPv6 address the first half, which names the home.
[[nodiscard]] std::string address_of(const Connection& line);
// From now on this connection takes packets of any size the Connector allows.
void take_large(Connection& line);

}  // namespace openmoo2::net
