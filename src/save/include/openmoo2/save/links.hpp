// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The links between the records of a save (#689, #714, #991): stars name planets, planets stars and colonies, colonies
// planets, ships stars, leaders their post. The turn uses these numbers as places in its tables, and a few others as
// the length of a list inside a record, so an impossible one is found at loading.
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/save/save.hpp"

namespace openmoo2::save {

// From `colonist` on no records of their own: entries of a list inside a record.
enum class RecordKind : std::uint8_t {
    star,
    planet,
    colony,
    ship,
    empire,
    leader,
    colonist,
    people_kind,
    building,
    traveller
};

// Record `record` of a kind names number `number` of another kind, and there are only `count` of those. With `holds` it
// does not name one but says that it has `number` of them, and it has room for `count`.
struct BrokenLink {
    RecordKind kind = RecordKind::star;
    std::size_t record = 0;
    RecordKind names = RecordKind::planet;
    int number = 0;
    std::size_t count = 0;
    bool holds = false;
    friend bool operator==(const BrokenLink&, const BrokenLink&) = default;
};

// The first number of a record in use that leads out of its table or counts more than its list holds; nullopt for every
// save the original writes. Records not in use may hold rests of an older game and are not looked at. What is looked at
// and what is not: docs/design/save-games.md "Impossible numbers".
[[nodiscard]] std::optional<BrokenLink> broken_link(const SaveFile& save);

}  // namespace openmoo2::save
