// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the audience scene shows (docs/re/diplomacy-audience.md): the other empire's ambassador as a hologram, the menu
// of what the viewer may do with that empire and the empire's greeting. Plain records with the original's field
// meanings; the save layer fills them from the viewer's records. The menu's actions are commands (commands.hpp).
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

// The eight menu entries in the original's order.
enum class AudienceEntry : std::uint8_t {
    propose_treaty,
    break_treaty,
    demand,
    offer_gift,
    exchange_tech,
    declare_war,
    surrender,
    good_bye,
};
inline constexpr std::size_t kAudienceEntries = 8;
// JIMTEXT messages of the entries of the full menu (the question is message 30) and of the restricted menu an empire
// with the race pick +0x8B2 gets: peace treaty (only while a war runs), declare war (only while none runs), surrender,
// good bye.
inline constexpr std::array<std::uint8_t, kAudienceEntries> kFullMenuMessages{31, 32, 33, 34, 35, 36, 37, 38};
inline constexpr std::array<std::uint8_t, kAudienceEntries> kRestrictedMenuMessages{43, 36, 37, 38, 0, 0, 0, 0};

// What the demand and gift menus offer now (docs/re/diplomacy-actions.md): which entries are usable and the lists the
// pickers show. Entries in the original's order: demand 0 war on, 1 peace with, 2 break alliance with, 3 and 4 tribute
// 5% and 10%, 5 stop spying, 6 technology, 7 system, 8 remove fleet; gift 0 and 1 tribute 5% and 10%, 2 technology, 3
// system, 4 money. Technology lists are in the original's order (best first).
struct AudienceOffers {
    std::array<bool, 9> demand{};
    std::array<std::vector<std::uint8_t>, 3> demand_empires{};  // the empires of demands 0, 1, 2
    std::vector<std::uint16_t> demand_techs{};
    std::array<bool, 5> gift{};
    std::vector<std::uint16_t> gift_techs{};
    std::vector<std::int32_t> gift_money{};
    // The stars the empire may hand over to the player (demand 7) and the player to the empire (gift 3): star numbers.
    // They need the rule tables (the supply range), so the save layer adds them (`add_system_offers`), not
    // `audience_offers`.
    std::vector<std::uint8_t> demand_systems{};
    std::vector<std::uint8_t> gift_systems{};

    // The exchange lists (0x26D19): per line the technology the player gets and the one the empire wants for it (0: the
    // empire is not interested, 1: the original's placeholder). Built with a draw of the generator that is not kept.
    std::vector<std::pair<std::uint16_t, std::uint16_t>> exchange{};
    friend bool operator==(const AudienceOffers&, const AudienceOffers&) = default;
};

// One star of the system picker's map (docs/re/diplomacy-actions.md "The map picker"): its place inside the picker's
// box and the picture number (`colour_picture`) of the empire that holds it (-1: none, drawn white; 9: a black hole).
struct AudienceStarDot {
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::int8_t colour = -1;
    std::int16_t field_x = 0;  // the upper left corner of its mouse field, whose scale differs a little
    std::int16_t field_y = 0;
    friend bool operator==(const AudienceStarDot&, const AudienceStarDot&) = default;
};

// What an empire that came by itself asks (docs/re/diplomacy-actions.md "Requests of other empires"): after the
// greeting its message comes with the answers. Message 0 = the usual audience.
struct AudienceRequest {
    std::uint8_t message = 0;            // number in the diplomacy texts
    std::uint32_t wording = 0;           // the generator right before the pick of the message's wording
    std::vector<std::uint16_t> techs{};  // message 0x65: the technologies to choose from, best first
    friend bool operator==(const AudienceRequest&, const AudienceRequest&) = default;
};

// The themes 1 to 13 belong to the races, the next three to hostile words.
inline constexpr std::uint8_t kFirstHostileTheme = 14;
inline constexpr std::uint32_t kHostileThemes = 3;
// The one a scene plays while the words are hostile: the first draw of the scene.
[[nodiscard]] constexpr std::uint8_t draw_hostile_theme(Rng& rng) noexcept {
    return static_cast<std::uint8_t>(kFirstHostileTheme + rng.rnd0(kHostileThemes));
}

// Everything the audience screen shows.
struct AudienceView {
    std::uint8_t viewer = 0;                     // the empire that asks for the audience (the commands' player)
    std::uint8_t empire = 0;                     // the other empire
    std::uint8_t race = 0;                       // its race: the scene is DIPLOMAT.LBX 13 + 2 race and 14 + 2 race
    std::uint8_t colour = 0;                     // its colour 0..12: the colour of the header
    std::string leader{};                        // its leader's name (placeholder 0x83 of the greeting)
    std::string race_name{};                     // its race's name in its record (placeholder 0x82, the header)
    std::string viewer_race_name{};              // the viewer's race's name in its record (placeholder 0x81)
    std::string viewer_leader{};                 // the viewer's leader (placeholder 0x80)
    bool talks = true;                           // false: the empire refuses the audience (a short scene, no menu)
    std::uint8_t refusal_message = 0x7E;         // DIPLOMS entry of the refusal when it does not talk (0x7E or 0x7F)
    bool dislikes = false;                       // the empire's attitude is below -12: the second kind of greeting
    std::size_t entry_count = kAudienceEntries;  // the menu has 8 entries, the restricted one 4; the last is "good bye"
    std::array<std::uint8_t, kAudienceEntries> messages = kFullMenuMessages;  // JIMTEXT message of every entry
    std::array<bool, kAudienceEntries> enabled{};                             // usable entries (the others are dim)
    // The treaty submenu's entries (trade, research, peace, pact, alliance) and the break submenu's (trade, research,
    // tribute, pact, alliance) that are usable now; the other entries of both are dim (docs/re/diplomacy-actions.md).
    std::array<bool, 5> treaty_enabled{};
    std::array<bool, 5> break_enabled{};
    AudienceOffers offers{};
    std::vector<AudienceStarDot> star_dots{};  // by star number; empty = no map (the pickers list the stars)
    std::vector<std::string> star_names{};     // the stars' names, by number (the system pickers list them)
    std::vector<std::string> empire_names{};   // the leader names of the empires, by number (the pickers list them)
    // The empire came by itself after a turn (docs/re/turn-reports.md "Messages of other empires"): `refusal_message`
    // is what it says, there is no menu and the next click ends the scene. `facts`: the texts for the placeholder codes
    // above 0x83 of that message.
    bool statement = false;
    std::map<std::uint8_t, std::string> facts{};
    std::optional<std::uint32_t> pick{};  // a given wording of the statement or request (captures), by its place
    std::uint32_t greeting_wording = 0;   // the generator right before the pick of the greeting's wording
    // The music while the empire's words are hostile: 14 to 16, picked by the first draw of the scene (#1004).
    std::uint8_t hostile_theme = kFirstHostileTheme;
    AudienceRequest request{};
    friend bool operator==(const AudienceView&, const AudienceView&) = default;
};

}  // namespace openmoo2::sim
