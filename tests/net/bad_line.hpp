// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A line inside one program that is as bad as a test wants it (#1971). As the library of the real line (#2483) it
// brings every packet once, whole and in its order, as long as it lives: what the weather loses or shortens comes
// later, and whatever was sent behind it waits. A `raw` one brings them as they come: lost, twice, shortened and in
// another order. Both are cut. Everything follows from a seed and a clock the test moves, so a run is the same
// everywhere. It is a net::Connector as a real one would be; the place is a word of its own.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/net/connection.hpp"

namespace bad_line {

using openmoo2::net::Millis;
using Packet = std::vector<std::uint8_t>;

// How bad it is. The chances are for 10,000 packets.
struct Weather {
    int lost = 0, twice = 0;
    int shortened = 0, cut = 0;
    Millis least = 0, most = 0;  // on the way; packets overtake each other when these differ
    std::size_t largest = 1200;
    bool raw = false;
};
inline constexpr Millis kSentAgain = 200;  // so much later comes what was lost
struct Counts {
    int sent = 0, lost = 0, twice = 0, shortened = 0, cut = 0, overtaken = 0;
};

class Connector final : public openmoo2::net::Connector {
public:
    // `clock` outlives it.
    Connector(const Millis& clock, Weather weather, std::uint32_t seed) : world_(std::make_shared<World>(clock)) {
        world_->weather = weather;
        world_->luck = seed;
    }
    openmoo2::Expected<std::string, std::string> listen() override {
        listens_ = true;
        return std::string{"the next room"};
    }
    void stop_listening() override { listens_ = false; }
    std::unique_ptr<openmoo2::net::Connection> accept() override {
        if (arrived_.empty()) {
            return nullptr;
        }
        auto next = std::move(arrived_.front());
        arrived_.pop_front();
        return next;
    }
    std::unique_ptr<openmoo2::net::Connection> connect(const std::string& place) override {
        if (place != "the next room" || !listens_) {
            return nullptr;
        }
        const auto wire = std::make_shared<Wire>();
        wire->world = world_;
        arrived_.push_back(std::make_unique<End>(wire, 0));
        return std::make_unique<End>(wire, 1);
    }

    [[nodiscard]] Weather& weather() noexcept { return world_->weather; }
    [[nodiscard]] const Counts& counts() const noexcept { return world_->counts; }
    // Sees every packet as it is sent; 0 = from the one who was called, 1 = from the one who called.
    std::function<void(int, std::span<const std::uint8_t>)>& listener() noexcept { return world_->listener; }

private:
    struct World {
        explicit World(const Millis& c) : clock(c) {}
        const Millis& clock;
        Weather weather{};
        Counts counts{};
        std::uint32_t luck = 1;
        std::function<void(int, std::span<const std::uint8_t>)> listener{};
        std::uint32_t roll(std::uint32_t below) {
            luck = luck * 1664525U + 1013904223U;
            return below == 0 ? 0 : (luck >> 8U) % below;
        }
        bool happens(int chance) { return chance > 0 && roll(10000) < static_cast<std::uint32_t>(chance); }
    };
    struct Wire {
        struct Under {
            Millis due = 0;
            std::uint64_t number = 0;
            Packet data{};
        };
        std::shared_ptr<World> world{};
        std::vector<Under> to[2]{};
        std::uint64_t numbers = 0;
        std::uint64_t last[2]{};
        Millis last_due[2]{};
        bool open = true;
    };
    class End final : public openmoo2::net::Connection {
    public:
        End(std::shared_ptr<Wire> wire, int side) : wire_(std::move(wire)), side_(side) {}
        ~End() override { wire_->open = false; }
        void send(std::span<const std::uint8_t> packet) override {
            World& w = *wire_->world;
            if (!wire_->open) {
                return;
            }
            ++w.counts.sent;
            if (w.listener) {
                w.listener(side_, packet);
            }
            if (w.happens(w.weather.cut)) {
                ++w.counts.cut;
                wire_->open = false;
                wire_->to[0].clear();
                wire_->to[1].clear();
                return;
            }
            const int copies = w.happens(w.weather.lost) ? 0 : w.happens(w.weather.twice) ? 2 : 1;
            w.counts.lost += copies == 0 ? 1 : 0;
            w.counts.twice += copies == 2 ? 1 : 0;
            if (!w.weather.raw) {
                const bool shortened = w.happens(w.weather.shortened);
                w.counts.shortened += shortened ? 1 : 0;
                const auto more = static_cast<std::uint32_t>(w.weather.most - w.weather.least + 1);
                const Millis due =
                    w.clock + w.weather.least + Millis{w.roll(more)} + (copies == 0 || shortened ? kSentAgain : 0);
                Millis& last = wire_->last_due[1 - side_];
                w.counts.overtaken += due < last ? 1 : 0;
                last = std::max(last, due);
                wire_->to[1 - side_].push_back(
                    {.due = last, .number = ++wire_->numbers, .data = Packet(packet.begin(), packet.end())});
                return;
            }
            for (int n = 0; n < copies; ++n) {
                Packet data(packet.begin(), packet.end());
                if (w.happens(w.weather.shortened)) {
                    ++w.counts.shortened;
                    data.resize(w.roll(static_cast<std::uint32_t>(data.size())));
                }
                const auto more = static_cast<std::uint32_t>(w.weather.most - w.weather.least + 1);
                wire_->to[1 - side_].push_back({.due = w.clock + w.weather.least + Millis{w.roll(more)},
                                                .number = ++wire_->numbers,
                                                .data = std::move(data)});
            }
        }
        std::optional<Packet> receive() override {
            auto& row = wire_->to[side_];
            if (!wire_->world->weather.raw) {
                if (row.empty() || nothing_arrives() || row.front().due > wire_->world->clock) {
                    return std::nullopt;
                }
                Packet out = std::move(row.front().data);
                row.erase(row.begin());
                return out;
            }
            const auto next =
                std::ranges::min_element(row, {}, [](const Wire::Under& u) { return std::pair{u.due, u.number}; });
            if (next == row.end() || next->due > wire_->world->clock) {
                return std::nullopt;
            }
            wire_->world->counts.overtaken += next->number < wire_->last[side_] ? 1 : 0;
            wire_->last[side_] = std::max(wire_->last[side_], next->number);
            Packet out = std::move(next->data);
            row.erase(next);
            return out;
        }
        std::size_t largest_packet() const noexcept override { return wire_->world->weather.largest; }
        // Whoever closes it is through at once; the other side notices when everything sent before has arrived. Of a
        // cut both hear at once.
        bool open() const noexcept override {
            return wire_->open || (!closed_ && !wire_->to[side_].empty() && !nothing_arrives());
        }
        void close() override {
            closed_ = true;
            wire_->open = false;
        }

    private:
        // In such a weather all is lost, however often it is sent.
        [[nodiscard]] bool nothing_arrives() const noexcept {
            return !wire_->world->weather.raw && wire_->world->weather.lost >= 10000;
        }
        std::shared_ptr<Wire> wire_;
        int side_;
        bool closed_ = false;
    };

    std::shared_ptr<World> world_;
    std::deque<std::unique_ptr<openmoo2::net::Connection>> arrived_{};
    bool listens_ = false;
};

}  // namespace bad_line
