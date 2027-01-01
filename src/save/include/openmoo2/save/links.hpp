// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The links between the records of a save (#689, #714, #991): stars name planets, planets stars and colonies, colonies
// planets, ships stars, leaders their post. The turn uses these numbers as places in its tables, and a few others as
// the length of a list inside a record, so an impossible one is found at loading.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/save/save.hpp"

namespace openmoo2::save {

// From `colonist` on no records of their own: entries of a list inside a record, and the forms of government.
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
    traveller,
    government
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

// A colony that had more colonists than the 42 it has places for (#1183).
struct CrowdedColony {
    std::size_t colony = 0;
    std::uint8_t owner = 0;
    std::uint8_t people = 0;  // as the file says
    friend bool operator==(const CrowdedColony&, const CrowdedColony&) = default;
};
// Until #1183 a colony could get a 43rd colonist and more; their words lie on the growth and the figures behind the
// list. Leaves the first 42, whatever number the file says; the words behind them are never read as people. Growth that
// they covered, or that no colony can have, starts again at 0; what the colony makes has to be calculated again by the
// caller.
[[nodiscard]] std::vector<CrowdedColony> take_surplus_away(SaveFile& save);

// Until #1184 a refused ruling of the council could give a colony to "8 + n" (with 13 empires 16 + n), which only means
// that its star was offered to empire n. Gives these colonies to n when he is still in the game, else to the computer
// empire with the most colonies, and returns the new owners, each once. Without any taker, and for every other
// impossible owner, nothing changes and `broken_link` refuses.
[[nodiscard]] std::vector<std::uint8_t> take_up_offers(SaveFile& save);

// The word of a 43rd colonist lay on growth numbers, and when somebody left the colony it could come to stand among the
// first 42 as a colonist of a kind that does not exist (#1183). Makes them people of the colony's owner and returns the
// owners, each once.
[[nodiscard]] std::vector<std::uint8_t> mend_kinds(SaveFile& save);

// Numbers that may just as well name nobody or nothing (#1386): a leader in service or offered whose employer is no
// empire of the game goes back among the free ones; the post of a leader, the officer of a ship, the governor of a
// star, the leader offered to an empire and the star a computer player gathers at become "none". Writes a line to the
// log for each and returns how many there were. `as_original` (Classic) leaves the one state alone that the original's
// own rules make and play on with: idle, employer 255.
[[nodiscard]] std::size_t mend_links(SaveFile& save, bool as_original);

// The first three are for the time right after reading, before anything else looks at the game: first the offers (the
// others name owners), then the surplus, then the kinds. The last one belongs right before `broken_link`.

}  // namespace openmoo2::save
