// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the proof of the code word (docs/design/network-library.md section 4, #2483): one who does not
// know the word sends any packets in any order, once to a host and once to a guest. He never gets in, nothing crashes,
// and he gets little back. The input is a row of packets as in net_channel_fuzz.cpp: two bytes for the length, then the
// packet; a length of 0xFFFF lets time pass. Build: preset linux-clang-sanitize; run: fuzz_net_word <corpus dir>.
// Seeds: py -3 -I tests/fuzz/make_net_seeds.py
#include <sodium.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "../../src/net/src/code_word.hpp"

using namespace openmoo2::net;

namespace {

void must(bool holds) {
    if (!holds) {
        __builtin_trap();
    }
}

struct Shared {
    std::deque<std::vector<std::uint8_t>> coming{};
    std::size_t sent = 0;
    bool open = true;
};
class Line final : public Connection {
public:
    explicit Line(std::shared_ptr<Shared> shared) : shared_(std::move(shared)) {}
    void send(std::span<const std::uint8_t> packet) override { shared_->sent += packet.size(); }
    std::optional<std::vector<std::uint8_t>> receive() override {
        if (shared_->coming.empty()) {
            return std::nullopt;
        }
        auto next = std::move(shared_->coming.front());
        shared_->coming.pop_front();
        return next;
    }
    std::size_t largest_packet() const noexcept override { return 1200; }
    bool open() const noexcept override { return shared_->open; }
    void close() override { shared_->open = false; }

private:
    std::shared_ptr<Shared> shared_;
};

// Everything he sends to one side of the proof.
void one_side(bool calls, std::span<const std::uint8_t> rest) {
    static const Known kWord = *known_from_word("ABCDEFGH");
    const auto shared = std::make_shared<Shared>();
    Millis now = 0;
    const auto clock = [&now] { return now; };
    auto line = std::make_unique<Line>(shared);
    ProvenConnection side =
        calls ? ProvenConnection(std::move(line), kWord, clock)
              : ProvenConnection(
                    std::move(line),
                    [](const KnownName& name) { return name == kWord.name ? std::optional{kWord} : std::nullopt; },
                    clock);
    side.send(std::vector<std::uint8_t>(30, 7));
    while (rest.size() >= 2) {
        const std::size_t length = rest[0] | (std::size_t{rest[1]} << 8U);
        rest = rest.subspan(2);
        if (length == 0xFFFF) {
            now += 2000;
        } else {
            const auto packet = rest.first(std::min(length, rest.size()));
            shared->coming.emplace_back(packet.begin(), packet.end());
            rest = rest.subspan(packet.size());
        }
        must(!side.receive());
    }
    must(!side.proven() && !side.agreed());
    must(shared->sent <= 400);
    must((side.why() == WordEnd::no) == shared->open);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    must(sodium_init() >= 0);
    one_side(true, {data, size});
    one_side(false, {data, size});
    return 0;
}
