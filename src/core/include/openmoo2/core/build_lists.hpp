// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The player's named build lists (#295, docs/design/build-lists.md): what a colony shall build, in order. They belong
// to the settings of the player, not to a game. No names of buildings here, only their numbers.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2 {

// Which new colonies get the list by themselves. At most one list per answer (assign_build_list).
enum class BuildListStart : std::uint8_t {
    none,
    every,  // every new colony without a list for its kind of planet
    rich,   // on planets with rich and ultra rich minerals
    poor,   // on planets with poor and ultra poor minerals
};
inline constexpr std::size_t kBuildListStartCount = 4;

struct BuildList {
    std::string name{};  // UTF-8, never empty
    BuildListStart start = BuildListStart::none;
    std::vector<std::int16_t> items{};  // building ids, trade goods, housing; each once
    friend bool operator==(const BuildList&, const BuildList&) = default;
};

inline constexpr std::int16_t kListTradeGoods = -2;  // the codes of the original's build queue
inline constexpr std::int16_t kListHousing = -3;
inline constexpr std::int16_t kListLastBuilding = 48;
inline constexpr std::size_t kMaxBuildLists = 30;
inline constexpr std::size_t kBuildListNameMax = 24;  // bytes

// Trade goods and housing never end, so a list has at most one of them, as its last item.
[[nodiscard]] constexpr bool endless_item(std::int16_t code) noexcept {
    return code == kListTradeGoods || code == kListHousing;
}
// What a list may hold: every building but number 11 (it asks for a planet each time), trade goods and housing.
// Ships are not: they are built when they are needed, and a design belongs to one game.
[[nodiscard]] bool build_list_item(std::int16_t code) noexcept;
// The items without repetitions and foreign codes, the endless one last (the last one named wins).
[[nodiscard]] std::vector<std::int16_t> tidy_build_items(const std::vector<std::int16_t>& items);
// A name without control characters and outer blanks, cut to kBuildListNameMax; "" when nothing is left.
[[nodiscard]] std::string tidy_build_list_name(std::string_view name);

// Gives list `index` the colonies of `start`; the list that had them before loses them.
void assign_build_list(std::vector<BuildList>& lists, std::size_t index, BuildListStart start);
// The list for a new colony on a planet of mineral class 0 (ultra poor) to 4 (ultra rich); null = none.
[[nodiscard]] const BuildList* build_list_for_new_colony(const std::vector<BuildList>& lists, int minerals) noexcept;

// One line of the settings file: "<none|every|rich|poor> | <items> | <name>"; the items are building numbers, `trade`
// and `housing`. nullopt when it is not understood.
[[nodiscard]] std::string format_build_list(const BuildList& list);
[[nodiscard]] std::optional<BuildList> parse_build_list(std::string_view text);

// What still waits for a colony outside the original's build queue: part of the game, kept in the Remake's save.
struct BuildWait {
    std::uint8_t empire = 0;
    std::uint16_t colony = 0;
    std::vector<std::int16_t> items{};
    // A colony that came to its empire inside a turn (natives who join): the list for new colonies is still to be put
    // on it, when its player is at his computer. No items then.
    bool new_colony = false;
    friend bool operator==(const BuildWait&, const BuildWait&) = default;
};
// "<empire> <colony> <item> <item> ..." or "<empire> <colony> new"
[[nodiscard]] std::string format_build_wait(const BuildWait& wait);
[[nodiscard]] std::optional<BuildWait> parse_build_wait(std::string_view line);

}  // namespace openmoo2
