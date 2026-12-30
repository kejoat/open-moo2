// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A net::Connector over GameNetworkingSockets, for the trial of #2457 (docs/design/network-library.md). The library
// runs a thread of its own; everything here is called by one thread and never waits. It listens on 127.0.0.1 only.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "openmoo2/net/connection.hpp"

namespace trial {

// The bad line the library plays on what this program sends, before it leaves.
struct Weather {
    float lost = 0;    // percent
    float twice = 0;   // percent
    float mixed = 0;   // percent that come late, so that others overtake them
    int late = 30;     // by so many ms
    int delay = 0;     // ms for every packet
    float jitter = 0;  // ms on average on top
};

// Starts and ends the library; one for each program, and it outlives every connection.
class Library {
public:
    explicit Library(const Weather& weather = {});
    ~Library();
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    // False when the library did not start: then nothing listens and nobody can be called.
    [[nodiscard]] static bool started() noexcept;
    // To be called in every frame as long as there are lines, or were some: a line that is closed still sends its last
    // words (a goodbye, a refusal), at most for three seconds. accept() and connect() do it, too; the end of the
    // library waits for them.
    static void look_after();
    // Lines that still do so.
    [[nodiscard]] static std::size_t leaving() noexcept;
    // Another weather from now on.
    static void weather(const Weather& weather);
};

// What the library says about a connection.
struct Facts {
    bool encrypted = false;
    bool knows_the_other = false;  // a certificate it trusts has proved who is there
};

struct Door;

struct LibraryWay {
    std::uint16_t port = 0;  // where listen() listens
    int cut_after = 0;       // every connection breaks after so many packets, 0 = never
    int first_packets = 0;   // bytes that a packet may have until take_large(), 0 = any
};

class LibraryConnector final : public openmoo2::net::Connector {
public:
    explicit LibraryConnector(LibraryWay way = {});
    ~LibraryConnector() override;
    LibraryConnector(const LibraryConnector&) = delete;
    LibraryConnector& operator=(const LibraryConnector&) = delete;

    openmoo2::Expected<std::string, std::string> listen() override;
    // Nobody new comes in; whoever is there stays, and listen() lets new ones in again. accept() still has to be
    // called.
    void stop_listening() override;
    std::unique_ptr<openmoo2::net::Connection> accept() override;
    // `place`: numbers only, "127.0.0.1:4000". A name is no place, so nobody is asked for one.
    std::unique_ptr<openmoo2::net::Connection> connect(const std::string& place) override;

private:
    LibraryWay way_;
    std::shared_ptr<Door> door_{};  // lives as long as somebody who came through it
};

// Nothing for a connection that is not one of this Connector, or not made yet.
[[nodiscard]] std::optional<Facts> facts_of(const openmoo2::net::Connection& line);
// The address of the other end without its port; of an IPv6 address the first half, which names the home.
[[nodiscard]] std::string address_of(const openmoo2::net::Connection& line);
// From now on this connection takes packets of any size the Connector allows.
void take_large(openmoo2::net::Connection& line);
// Whether the library would listen when it may take only people with a certificate.
[[nodiscard]] bool listens_with_certificates_only(std::uint16_t port);

}  // namespace trial
