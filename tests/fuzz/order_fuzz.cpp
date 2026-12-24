// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the text form of an order (docs/design/commands.md), as it stands in saves and recordings:
// arbitrary bytes never crash, and an order that is read comes back the same from its own text.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_order <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_order_seeds.py
#include <cstddef>
#include <cstdint>
#include <string>

#include "openmoo2/sim/commands.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2;
    const std::string text(data, data + size);
    const auto order = sim::parse_command(text);
    if (!order.has_value()) {
        return 0;  // refused: fine
    }
    const auto again = sim::parse_command(sim::to_text(*order));
    if (!again.has_value() || !(*again == *order)) {
        __builtin_trap();
    }
    return 0;
}
