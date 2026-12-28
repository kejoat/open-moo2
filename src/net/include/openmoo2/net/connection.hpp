// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two interfaces of S52 (docs/design/network-messages.md section 1). Behind `Connector` stands whatever carries
// packets between two programs (S66: a library), behind `Finder` whatever brings two people together (an address, the
// short codes of the project's server, one day the friends list of a store). Neither knows the other or the game, so
// each can be replaced alone. No function waits: whoever uses them asks again.
//
// Nothing implements them in the program yet; the tests do, inside one program (tests/net/bad_line.hpp).
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::net {

// Milliseconds of a clock that only goes forward. Nobody here reads a clock: the time comes in as an argument.
using Millis = std::int64_t;

// A line to one other program. It carries packets of bytes, each whole or not at all. It may lose them, bring them
// late, twice or in another order: `Channel` puts that right. Encryption is its own business (S53).
class Connection {
public:
    Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    virtual ~Connection() = default;

    // At most largest_packet() bytes; without effect after the end.
    virtual void send(std::span<const std::uint8_t> packet) = 0;
    // The next packet that has arrived.
    [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> receive() = 0;
    // The same as long as the connection lives, at least kSmallestPacket.
    [[nodiscard]] virtual std::size_t largest_packet() const noexcept = 0;
    // False once either side has closed it or it broke; what the other side sent before it closed can still be received
    // then, or keeps the line open until it has arrived. While it is still being made it counts as open.
    [[nodiscard]] virtual bool open() const noexcept = 0;
    virtual void close() = 0;
};
inline constexpr std::size_t kSmallestPacket = 512;

// Makes connections. A place is a text only the Connector reads: an address and port, or what its library needs.
class Connector {
public:
    Connector() = default;
    Connector(const Connector&) = delete;
    Connector& operator=(const Connector&) = delete;
    virtual ~Connector() = default;

    // From now on others can reach this program. Gives the place where; the error is a sentence for the log.
    [[nodiscard]] virtual Expected<std::string, std::string> listen() = 0;
    virtual void stop_listening() = 0;
    // The next one who has come; null = nobody.
    [[nodiscard]] virtual std::unique_ptr<Connection> accept() = 0;
    // Null when the text is no place. A place where nobody answers gives a connection that ends.
    [[nodiscard]] virtual std::unique_ptr<Connection> connect(const std::string& place) = 0;
};

// Brings two people together: one has a word to read out, the other one types it in.
class Finder {
public:
    using Found = std::optional<Expected<std::string, std::string>>;  // nothing = not yet

    Finder() = default;
    Finder(const Finder&) = delete;
    Finder& operator=(const Finder&) = delete;
    virtual ~Finder() = default;

    // The host: makes the place findable. `word()` is what he tells the others.
    virtual void offer(const std::string& place) = 0;
    [[nodiscard]] virtual Found word() = 0;
    virtual void withdraw() = 0;
    // The guest: looks for the place behind a word.
    virtual void look_for(const std::string& word) = 0;
    [[nodiscard]] virtual Found place() = 0;
};

}  // namespace openmoo2::net
