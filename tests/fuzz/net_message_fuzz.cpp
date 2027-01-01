// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the messages of a network game (docs/design/network-messages.md section 3, #1971): the first
// byte is the kind, the rest the message. Whatever comes is refused or read, and what was read goes out again as a
// message that reads the same.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_net_message <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_net_seeds.py
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/app/net_messages.hpp"

using namespace openmoo2;
using app::NetKind;

namespace {

void must(bool holds) {
    if (!holds) {
        __builtin_trap();
    }
}

// Written, read and written once more: the same bytes. `same`: the message that came has only one form.
template <class Read, class Write>
void there_and_back(std::span<const std::uint8_t> bytes, Read read, Write write, bool same) {
    const auto first = read(bytes);
    if (!first) {
        must(!first.error().empty());
        return;
    }
    const auto written = write(*first);
    must(written.has_value());
    must(!same || std::vector<std::uint8_t>(bytes.begin(), bytes.end()) == *written);
    const auto again = read(*written);
    must(again.has_value());
    const auto twice = write(*again);
    must(twice.has_value() && *twice == *written);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size == 0) {
        return 0;
    }
    const auto kind = static_cast<NetKind>(data[0] % 12);
    const std::span<const std::uint8_t> bytes(data + 1, size - 1);
    if (bytes.size() > app::largest_message(kind)) {
        return 0;  // the channel lets none through
    }
    // A copy goes as the changes of the last one; every reader and writer here begins with the same.
    const app::CopyMemory last{.last = std::vector<std::uint8_t>(500, 7)};
    switch (kind) {
        case NetKind::hello:
            // One of a later form may have more behind it.
            there_and_back(bytes, app::read_hello, app::write_hello, false);
            break;
        case NetKind::list:
            there_and_back(bytes, app::read_list, app::write_list, true);
            break;
        case NetKind::seat:
            there_and_back(bytes, app::read_seat, app::write_seat, true);
            break;
        case NetKind::request:
        case NetKind::own_lines:
            there_and_back(
                bytes, [kind](std::span<const std::uint8_t> b) { return app::read_request(b, kind); },
                app::write_request, true);
            break;
        case NetKind::answer:
            there_and_back(
                bytes,
                [&last](std::span<const std::uint8_t> b) {
                    app::CopyMemory memory = last;
                    return app::read_answer(b, memory);
                },
                [&last](const app::Answer& a) {
                    app::CopyMemory memory = last;
                    return app::write_answer(a, memory);
                },
                false);
            break;
        case NetKind::question:
            there_and_back(
                bytes,
                [&last](std::span<const std::uint8_t> b) {
                    app::CopyMemory memory = last;
                    return app::read_question(b, memory);
                },
                [&last](const app::NetQuestion& q) {
                    app::CopyMemory memory = last;
                    return app::write_question(q, memory);
                },
                false);
            break;
        case NetKind::reply:
            there_and_back(bytes, app::read_reply, app::write_reply, true);
            break;
        case NetKind::turn:
            there_and_back(bytes, app::read_turn, app::write_turn, true);
            break;
        case NetKind::room:
            there_and_back(bytes, app::read_room, app::write_room, true);
            break;
        case NetKind::choice:
            there_and_back(bytes, app::read_choice, app::write_choice, true);
            break;
    }
    return 0;
}
