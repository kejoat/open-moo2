// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Shared by the tests of the table-based ports (leaders, events, council, end of the game; issue #129): the layout of
// the generated cases (original/tools/world_cases.py) and the replay of one operation against the model's result.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/record_table.hpp"

namespace openmoo2::sim::world_cases {

// Bytes of a table at an offset, as hex.
struct Chunk {
    std::uint32_t off;
    const char* hex;
};
// One changed byte expected after an operation.
struct Diff {
    std::uint8_t table;
    std::uint32_t pos;
    std::uint8_t value;
};
// One operation: routine code, up to four arguments and whether the model raised an error.
struct Op {
    std::uint8_t code;
    std::int64_t a, b, c, d;
    bool error;
    std::int64_t result;
    std::uint32_t rng;
    std::vector<std::int32_t> list;
    std::vector<Diff> diffs;
    std::vector<std::vector<std::int32_t>> effects;
};
// Parameters, seed, start tables and the operations with their expected results.
struct Case {
    const char* name;
    std::vector<std::int64_t> params;
    std::uint32_t seed;
    std::vector<std::vector<Chunk>> tables;
    std::vector<Op> ops;
};

// Value of one lower case hex digit.
inline int hex_digit(char c) {
    return c <= '9' ? c - '0' : c - 'a' + 10;
}

// Writes a case's sparse hex chunks into a table.
inline void load_chunks(RecordTable& t, const std::vector<Chunk>& chunks) {
    auto& bytes = t.bytes();
    for (const auto& chunk : chunks) {
        const std::string h = chunk.hex;
        for (std::size_t i = 0; i + 1 < h.size(); i += 2) {
            bytes[chunk.off + i / 2] = static_cast<std::uint8_t>(hex_digit(h[i]) * 16 + hex_digit(h[i + 1]));
        }
    }
}

// What one operation returned.
struct Outcome {
    bool error = false;
    std::int64_t result = 0;
    std::vector<std::int32_t> list{};
};

// Replays every operation of `c` on a fresh world made by `Adapter` and returns the number of mismatches (the first few
// are reported with CHECK when `report` is set). An Adapter provides: `State make(const Case&)`,
// `Outcome run(State&, const Op&)`, `std::vector<const RecordTable*> tables(const State&)`, `std::uint32_t rng(const
// State&)` and `std::vector<std::vector<std::int32_t>> effects(const State&)`.
template <class Adapter>
int replay_case(const Case& c, Adapter& ad, bool report) {
    using State = decltype(ad.make(c));
    int bad = 0;
    const State start = ad.make(c);
    for (const auto& op : c.ops) {
        State s = start;
        const Outcome got = ad.run(s, op);
        const std::string tag = std::string(c.name) + " op " + std::to_string(op.code) + " (" + std::to_string(op.a) +
                                ", " + std::to_string(op.b) + ", " + std::to_string(op.c) + ")";
        bool ok = got.error == op.error;
        if (ok && !op.error) {
            ok = got.result == op.result && got.list == op.list && ad.rng(s) == op.rng;
            const auto want_tables = ad.tables(start);
            const auto got_tables = ad.tables(s);
            std::uint32_t faults = 0;
            std::vector<std::vector<std::uint8_t>> want;
            for (const auto* t : want_tables) {
                want.push_back(t->bytes());
            }
            for (const auto& d : op.diffs) {
                want[d.table][d.pos] = d.value;
            }
            bool tables_ok = true;
            for (std::size_t t = 0; t < got_tables.size(); ++t) {
                faults += got_tables[t]->faults();
                tables_ok = tables_ok && want[t] == got_tables[t]->bytes();
            }
            ok = ok && tables_ok && faults == 0 && ad.effects(s) == op.effects;
            if (!ok && report) {
                INFO(tag << ": result " << got.result << " want " << op.result << ", rng " << ad.rng(s) << " want "
                         << op.rng << ", faults " << faults);
                CHECK(got.result == op.result);
                CHECK(got.list == op.list);
                CHECK(ad.rng(s) == op.rng);
                CHECK(tables_ok);
                CHECK(faults == 0);
                CHECK(ad.effects(s) == op.effects);
            }
        } else if (!ok && report) {
            FAIL_CHECK(tag << ": error flag " << got.error << " want " << op.error);
        }
        bad += ok ? 0 : 1;
    }
    return bad;
}

}  // namespace openmoo2::sim::world_cases
