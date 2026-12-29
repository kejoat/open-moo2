// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Numbers of his own for each person at another computer (network play step 2, #1722, docs/design/one-door.md). In the
// game planets, colonies and ships have the number of their place in a table, and the gaps between the numbers somebody
// knows tell how many there are that he does not know. In his copy every record has the number under which he learned
// of it. The numbers follow from what his copies have shown him and from nothing else, so they can tell nothing more.
//
// A planet keeps its number for good. A colony has it as long as he knows it, one on the same planet gets the same. A
// ship of somebody else has it while he sees it; seen again it is another one to him. The table of a copy has no more
// places than the game, so the number of a record that is gone is given out again, but never in the same turn: an order
// or answer that is still on its way cannot mean another ship.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/order_numbers.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::save {

inline constexpr std::uint16_t kNoRecord = 0xFFFF;

// His numbers are the places in these lists.
struct PersonNumbers {
    struct Colony {
        std::uint16_t planet = kNoRecord;  // of the game, where it stands or stood last
        bool known = false;                // now
        std::uint32_t gone = 0;            // the date he knew it last, when it is gone
        friend bool operator==(const Colony&, const Colony&) = default;
    };
    struct Ship {
        std::uint16_t slot = kNoRecord;  // of the game; none = gone
        std::uint32_t gone = 0;
        std::uint8_t owner = 0xFF, builder = 0xFF;
        std::uint16_t built = 0;  // its date
        std::uint64_t look = 0;   // check number of what he sees of it that stays: name, hull, picture, owner
        friend bool operator==(const Ship&, const Ship&) = default;
    };
    std::vector<std::uint16_t> planets{};  // of the game
    std::vector<Colony> colonies{};
    std::vector<Ship> ships{};
    [[nodiscard]] bool empty() const noexcept { return planets.empty() && colonies.empty() && ships.empty(); }
    friend bool operator==(const PersonNumbers&, const PersonNumbers&) = default;
};

// Takes in what a copy with the numbers of the game (copy_for) shows him: new records get their number, in an order
// that depends on what he sees of them alone.
void learn(PersonNumbers& numbers, const SaveFile& game, const SaveFile& copy, sim::PlayerId person);

// The copy with his numbers instead of the game's, after learn(). Free places of the tables that the turn keeps for his
// new ships and colonies are in it, but no more ships than his build lists can take: how many there really are would
// tell how many ships all empires have. Whoever knows more than 256 planets gets a copy with one star and five planet
// records more than the original's tables, because only then a message or a colonist under way can name them all.
[[nodiscard]] Expected<SaveFile, SaveError> with_his_numbers(const SaveFile& copy, const PersonNumbers& numbers,
                                                             sim::PlayerId person, std::string_view name = "<copy>");

// The three steps at once: copy_for, learn, with_his_numbers.
[[nodiscard]] Expected<SaveFile, SaveError> numbered_copy_for(const SaveFile& game, sim::PlayerId person,
                                                              const sim::ViewOptions& view,
                                                              std::span<const std::string> journal,
                                                              PersonNumbers& numbers, std::string_view name = "<copy>",
                                                              const ToldNow& told = {});

// One number of his as the game's, and back; nullopt = he does not know such a record (now).
[[nodiscard]] std::optional<std::uint16_t> planet_of_game(const PersonNumbers& numbers, std::uint16_t his) noexcept;
[[nodiscard]] std::optional<std::uint16_t> colony_of_game(const PersonNumbers& numbers, const SaveFile& game,
                                                          std::uint16_t his) noexcept;
[[nodiscard]] std::optional<std::uint16_t> ship_of_game(const PersonNumbers& numbers, std::uint16_t his) noexcept;
[[nodiscard]] std::optional<std::uint16_t> his_planet(const PersonNumbers& numbers, std::uint16_t planet) noexcept;
[[nodiscard]] std::optional<std::uint16_t> his_colony(const PersonNumbers& numbers, const SaveFile& game,
                                                      std::uint16_t colony) noexcept;
[[nodiscard]] std::optional<std::uint16_t> his_ship(const PersonNumbers& numbers, std::uint16_t ship) noexcept;
// Both ways for orders. The numbers and the game have to outlive the map.
[[nodiscard]] sim::NumberMap to_game_numbers(const PersonNumbers& numbers, const SaveFile& game);
[[nodiscard]] sim::NumberMap to_his_numbers(const PersonNumbers& numbers, const SaveFile& game);

// What stands beside his copy (copy_sidecar_for) with his numbers: waiting items, exploring ships and the places in his
// message log. `back`: from his numbers to the game's. A line about a record he does not know loses its place, or is
// left out when it is nothing without it. A message about a colony or fleet that is gone leads to its star.
[[nodiscard]] Sidecar with_other_numbers(Sidecar beside, const PersonNumbers& numbers, const SaveFile& game, bool back);

// The lines of a Remake save (section `nums`), so that he finds the same numbers when he comes back; no lines for a
// person without numbers, so none in any game at one computer.
[[nodiscard]] std::vector<std::string> number_lines(sim::PlayerId person, const PersonNumbers& numbers);
// Reads those of one person; a line that is none, or whose number is too large for the tables of `game`, is logged and
// left out.
[[nodiscard]] PersonNumbers parse_number_lines(std::span<const std::string> lines, sim::PlayerId person,
                                               const SaveFile& game);

}  // namespace openmoo2::save
