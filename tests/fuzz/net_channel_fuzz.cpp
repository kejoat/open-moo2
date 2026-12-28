// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the packets of a network game (docs/design/network-messages.md section 2, #1971): a channel
// that has something to send gets any packets in any order. It never crashes, gives no message that is larger than
// allowed, sends no packet that is larger than the line takes and does not answer a little with very much.
// The input is a row of packets: two bytes for the length, then the packet; a length of 0xFFFF lets time pass.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_net_channel <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_net_seeds.py
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "openmoo2/net/channel.hpp"

using namespace openmoo2;

namespace {

void must(bool holds) {
    if (!holds) {
        __builtin_trap();
    }
}

constexpr std::size_t kLargest = 5000, kPacket = 600;

struct Shared {
    std::deque<std::vector<std::uint8_t>> coming{};
    std::size_t sent = 0;
    bool open = true;
};
class Line final : public net::Connection {
public:
    explicit Line(std::shared_ptr<Shared> shared) : shared_(std::move(shared)) {}
    void send(std::span<const std::uint8_t> packet) override {
        must(packet.size() <= kPacket);
        shared_->sent += packet.size();
    }
    std::optional<std::vector<std::uint8_t>> receive() override {
        if (shared_->coming.empty()) {
            return std::nullopt;
        }
        auto next = std::move(shared_->coming.front());
        shared_->coming.pop_front();
        return next;
    }
    std::size_t largest_packet() const noexcept override { return kPacket; }
    bool open() const noexcept override { return shared_->open; }
    void close() override { shared_->open = false; }

private:
    std::shared_ptr<Shared> shared_;
};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const auto shared = std::make_shared<Shared>();
    net::Millis now = 0;
    net::Channel channel(
        std::make_unique<Line>(shared),
        [](std::uint8_t kind) { return kind < 200 ? std::optional{kLargest} : std::nullopt; }, now);
    channel.send(1, std::vector<std::uint8_t>(3000, 5), now);
    channel.send(2, std::vector<std::uint8_t>(3, 6), now);
    std::size_t packets = 0, passed = 0;
    std::span<const std::uint8_t> rest(data, size);
    while (rest.size() >= 2) {
        const std::size_t length = rest[0] | (std::size_t{rest[1]} << 8U);
        rest = rest.subspan(2);
        if (length == 0xFFFF) {
            now += 700;
            ++passed;
        } else {
            const auto packet = rest.first(std::min(length, rest.size()));
            shared->coming.emplace_back(packet.begin(), packet.end());
            rest = rest.subspan(packet.size());
            ++packets;
        }
        while (const auto message = channel.poll(now)) {
            must(message->bytes.size() <= kLargest && message->kind < 200);
        }
    }
    must((channel.ended() == net::Ended::no) == shared->open);
    // The two messages, for each packet at most one answer or a round of pieces, and what the time asks for.
    must(shared->sent <= 4000 + (packets + passed + 2) * (3600 + kPacket));
    return 0;
}
