// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Two people who know the same short code word prove it to each other, and nobody between them can read or change what
// they say (#2457, docs/design/network-library.md section 4). The word becomes a common key by CPace
// (draft-irtf-cfrg-cpace-21: ristretto255, SHA-512, initiator and responder), both sides show that they have it, and
// every packet is sealed with it (XChaCha20-Poly1305). All of it are functions of libsodium. A trial: nobody else has
// looked at it yet.
//
// The line below has to bring every packet once and in its order, as the library's reliable messages do.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/net/connection.hpp"

namespace trial {

using Point = std::array<std::uint8_t, 32>;
using Scalar = std::array<std::uint8_t, 32>;
using Hash = std::array<std::uint8_t, 64>;
using Data = std::span<const std::uint8_t>;

[[nodiscard]] Data data_of(std::string_view text) noexcept;

// The steps of CPace; a point that is none, or the neutral one, gives nothing.
[[nodiscard]] Point cpace_generator(Data word, Data channel, Data session);
[[nodiscard]] std::optional<Point> cpace_multiply(const Scalar& secret, const Point& point);
struct Share {
    Point point{};
    std::string who{};  // the associated data of the draft
};
[[nodiscard]] Hash cpace_key(Data session, const Point& common, const Share& caller, const Share& called);

enum class Side : std::uint8_t { calls, is_called };

// What the person types: letters and digits, as capitals; everything else is left out.
[[nodiscard]] std::string word_of(std::string_view typed);

class ProvenConnection final : public openmoo2::net::Connection {
public:
    ProvenConnection(std::unique_ptr<openmoo2::net::Connection> line, std::string_view word, Side side);

    void send(std::span<const std::uint8_t> packet) override;
    std::optional<std::vector<std::uint8_t>> receive() override;
    std::size_t largest_packet() const noexcept override;
    bool open() const noexcept override;
    void close() override;

    [[nodiscard]] bool proven() const noexcept { return proven_; }
    // The other one has not the same word, or somebody has changed a packet.
    [[nodiscard]] bool wrong() const noexcept { return wrong_; }

private:
    using Packet = std::vector<std::uint8_t>;
    bool take(const Packet& packet);  // of the proof; false = it is wrong
    void agree(const Point& caller, const Point& called, const Point& common);
    void seal(std::span<const std::uint8_t> packet);
    void fail();

    std::unique_ptr<openmoo2::net::Connection> line_;
    std::string word_;
    Side side_;
    int next_step_ = 0;  // which packet of the proof is due
    std::array<std::uint8_t, 16> session_{};
    Scalar secret_{};
    Point own_{};
    Hash his_proof_{}, own_proof_{};
    std::array<std::uint8_t, 32> key_out_{}, key_in_{};
    std::uint64_t sent_ = 0, received_ = 0;
    std::vector<Packet> waiting_{};  // until the proof is there
    bool proven_ = false, wrong_ = false;
};

// Puts the code word on every connection of another Connector.
class WordConnector final : public openmoo2::net::Connector {
public:
    WordConnector(openmoo2::net::Connector& below, std::string_view word) : below_(below), word_(word_of(word)) {}
    openmoo2::Expected<std::string, std::string> listen() override { return below_.listen(); }
    void stop_listening() override { below_.stop_listening(); }
    std::unique_ptr<openmoo2::net::Connection> accept() override { return with(below_.accept(), Side::is_called); }
    std::unique_ptr<openmoo2::net::Connection> connect(const std::string& place) override {
        return with(below_.connect(place), Side::calls);
    }

private:
    std::unique_ptr<openmoo2::net::Connection> with(std::unique_ptr<openmoo2::net::Connection> line, Side side) const {
        return line ? std::make_unique<ProvenConnection>(std::move(line), word_, side) : nullptr;
    }
    openmoo2::net::Connector& below_;
    std::string word_;
};

}  // namespace trial
