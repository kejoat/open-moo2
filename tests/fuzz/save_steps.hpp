// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// For the fuzz targets of the saves (#1321): short inputs as patches on a whole save, and the steps the program takes
// with a save after it is parsed.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

#include "../save/synthetic_save.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"

namespace openmoo2::fuzz {

// Patches `buffer`: records of 5 bytes, a u32 little-endian offset (taken modulo the size) and a u8 value.
inline void patch(save::Bytes& buffer, std::span<const std::uint8_t> records) {
    for (std::size_t i = 0; i + 5 <= records.size(); i += 5) {
        const std::uint32_t off =
            static_cast<std::uint32_t>(records[i]) | (static_cast<std::uint32_t>(records[i + 1]) << 8) |
            (static_cast<std::uint32_t>(records[i + 2]) << 16) | (static_cast<std::uint32_t>(records[i + 3]) << 24);
        buffer[off % buffer.size()] = records[i + 4];
    }
}

// The image of a made-up game that passes every check at loading: 36 stars, 5 empires, 4 free colonies.
inline save::Bytes playable_game() {
    save::Bytes b = test::loadable_galaxy_save_bytes();
    b[save::kDifficultyOffset] = 2;
    b[0x25B] = 4;  // colony slots in use
    b[0x25C] = 0;
    return b;
}

// Ends the run with a finding; a statement of its own so that the report names the line.
inline void require(bool holds) {
    if (!holds) {
        std::abort();
    }
}

// The links between the records, the map's state and the turn's state. Every parsed save may be asked for them; where
// a state comes back, writing it into the same save must work and change no byte.
inline void after_parsing(const save::SaveFile& parsed) {
    using namespace openmoo2::save;
    (void)broken_link(parsed);
    const auto before = serialize_save(parsed, "fuzz");
    require(before.has_value());
    const auto unchanged = [&before](const SaveFile& written) {
        const auto after = serialize_save(written, "fuzz");
        return after.has_value() && *after == *before;
    };
    if (const auto game = to_game_state(parsed, "fuzz")) {
        SaveFile copy = parsed;
        require(!apply_game_state(copy, *game, "fuzz"));
        require(unchanged(copy));
    }
    if (const auto turn = to_turn_state(parsed, "fuzz")) {
        SaveFile copy = parsed;
        require(!apply_turn_state(copy, *turn, "fuzz"));
        require(unchanged(copy));
    }
}

}  // namespace openmoo2::fuzz
