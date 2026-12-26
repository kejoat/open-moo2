// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target for the recording of a game (#300, section `rply` of the Remake save): arbitrary bytes must never
// crash, hit undefined behaviour or ask for more memory than the limits allow. An accepted recording is written and
// read again to the same content; its orders are read and its patches applied as the player of the replay does it.
// Build: cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_replay <corpus dir>
// Seeds: py -3 -I tests/fuzz/make_replay_seeds.py
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/commands.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace openmoo2;
    auto read = app::parse_replay(std::span<const std::uint8_t>(data, size));
    if (!read.has_value()) {
        return 0;  // rejected: fine
    }
    const app::ReplayBytes out = app::encode_replay(read->record, read->end);
    const auto again = app::parse_replay(out);
    if (!again.has_value() || app::encode_replay(again->record, again->end) != out) {
        __builtin_trap();
    }
    const app::ReplayRecord& record = read->record;
    app::ReplayBytes image(record.image_size, 0);
    if (!app::apply_replay_patch(image, record.start)) {
        return 0;
    }
    (void)save::parse_save(image, "fuzz",
                           save::SaveLayout{.planet_slots = record.planet_slots,
                                            .star_slots = record.star_slots,
                                            .wide = record.wide,
                                            .colony_slots = record.colony_slots,
                                            .ship_slots = record.ship_slots});
    for (const app::ReplayEntry& entry : record.entries) {
        if (entry.kind == app::ReplayEntry::Kind::order) {
            const auto order = sim::parse_command(std::string(entry.data.begin(), entry.data.end()));
            if (order.has_value() && !sim::parse_command(sim::to_text(*order)).has_value()) {
                __builtin_trap();
            }
        }
        if (entry.kind == app::ReplayEntry::Kind::taken || entry.kind == app::ReplayEntry::Kind::change) {
            (void)app::apply_replay_patch(image, entry.data);
        }
    }
    return 0;
}
