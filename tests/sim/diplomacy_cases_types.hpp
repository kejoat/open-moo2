// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Types of the generated diplomacy and espionage cases (original/tools/diplomacy_unit_cases.py) and the helpers that
// replay them (issue #128).
#pragma once
#include <cstdint>
#include <vector>

namespace openmoo2::sim::dip_cases {

struct Chunk {
    std::uint16_t off;
    const char* hex;
};
struct Diff {
    std::uint8_t player;
    std::uint16_t off;
    std::uint8_t value;
};
struct Op {
    int code;
    std::vector<std::int64_t> args;
    bool error;
    std::vector<std::int64_t> out;
    std::uint32_t rng;
    std::vector<Diff> diffs;
    std::vector<std::vector<std::int64_t>> effects;  // {kind, a, b}
};
struct Case {
    const char* name;
    int difficulty;
    std::int64_t stardate;
    int mode;
    int galaxy_size;
    int flux;
    int tactical_off;
    int invaders;
    int players;
    std::uint32_t seed;
    std::vector<std::int64_t> hooks;          // answers of the galaxy lookups (see diplomacy_unit_cases.py)
    std::vector<std::vector<Chunk>> records;  // 8 player records
    std::vector<std::vector<Chunk>> tables;   // extra tables (espionage: leaders, colonies)
    std::vector<std::int64_t> params;         // extra numbers (espionage)
    std::vector<Op> ops;
};

}  // namespace openmoo2::sim::dip_cases
