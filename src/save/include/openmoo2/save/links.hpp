// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The links between the records of a save (#689, #714): stars name planets, planets stars and colonies, colonies
// planets, ships stars. The turn uses these numbers as places in its tables, so a damaged one is found at loading.
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/save/save.hpp"

namespace openmoo2::save {

enum class RecordKind : std::uint8_t { star, planet, colony, ship, empire };

// Record `record` of a kind names number `number` of another kind, and there are only `count` of those.
struct BrokenLink {
    RecordKind kind = RecordKind::star;
    std::size_t record = 0;
    RecordKind names = RecordKind::planet;
    int number = 0;
    std::size_t count = 0;
    friend bool operator==(const BrokenLink&, const BrokenLink&) = default;
};

// The first link of a record in use that leads out of its table; nullopt for every save the original writes. Records
// not in use may hold rests of an older game and are not looked at.
[[nodiscard]] std::optional<BrokenLink> broken_link(const SaveFile& save);

}  // namespace openmoo2::save
