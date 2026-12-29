// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A net::Connector over GameNetworkingSockets, for the trial of #2457 (docs/design/network-library.md). The library
// runs a thread of its own; everything here is called by one thread and never waits. It listens on 127.0.0.1 only.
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
};

// What the library says about a connection.
struct Facts {
    bool encrypted = false;
    bool knows_the_other = false;  // a certificate it trusts has proved who is there
};

class LibraryConnector final : public openmoo2::net::Connector {
public:
    // `port`: where listen() listens. `cut_after`: every connection breaks after so many packets, 0 = never.
    explicit LibraryConnector(std::uint16_t port = 0, int cut_after = 0) : port_(port), cut_after_(cut_after) {}
    ~LibraryConnector() override { stop_listening(); }
    LibraryConnector(const LibraryConnector&) = delete;
    LibraryConnector& operator=(const LibraryConnector&) = delete;

    openmoo2::Expected<std::string, std::string> listen() override;
    void stop_listening() override;
    std::unique_ptr<openmoo2::net::Connection> accept() override;
    // `place`: numbers only, "127.0.0.1:4000". A name is no place, so nobody is asked for one.
    std::unique_ptr<openmoo2::net::Connection> connect(const std::string& place) override;

private:
    std::uint16_t port_;
    int cut_after_;
    std::uint32_t listener_ = 0;
};

// Nothing for a connection that is not one of this Connector, or not made yet.
[[nodiscard]] std::optional<Facts> facts_of(const openmoo2::net::Connection& line);
// Whether the library would listen when it may take only people with a certificate.
[[nodiscard]] bool listens_with_certificates_only(std::uint16_t port);

}  // namespace trial
