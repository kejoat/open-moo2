// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the original tells the player after a turn (docs/re/turn-reports.md, issue #225): the news items of the random
// events (choice of the text entry and the draws that go with it), the announcement of an invader wave and the records
// of the turn summary (their texts: summary_messages.hpp). Pure integer code; texts never appear: an item names a text
// entry, the caller reads the player's own data.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/sim/turn_message.hpp"

namespace openmoo2::sim {

struct EconomyRules;
struct TurnState;

// ---- the news of the random events (docs/re/turn-reports.md section 2) ----

// The values a story's placeholder codes read (docs/re/turn-reports.md section 2). A kind sets only the ones its
// stories use; the others stay empty. `second` and `subject` are empire numbers (-1: none).
struct StoryArgs {
    int subject = -1;
    int second = -1;
    std::optional<int> colony;         // colony slot number
    std::optional<int> n1, n2;         // numbers; n1 also indexes the richness words
    std::optional<int> field;          // research field
    std::optional<int> leader_empire;  // empire whose emperor name is told
    std::optional<int> leader_record;  // leader record
    std::optional<int> star;
    std::optional<int> tech1, tech2;  // technology (application) numbers
    friend bool operator==(const StoryArgs&, const StoryArgs&) = default;
};

// One news story: event, variant and the values its text shows.
struct NewsItem {
    int slot = 0;  // event slot = kind number
    int kind = 0;
    int state = 0;    // 4, 5 or 6
    int variant = 0;  // 0..3
    int subject = 0;  // slot bytes as read when the news was built
    int target = 0;
    int a = 0;
    int b = 0;
    int timer = 0;
    int intro_entry = 0;  // entry of the intro line in the event text archive
    int story_entry = 0;  // entry of the story in the event text archive
    StoryArgs args{};
};

// The values of one slot's story as the original's story builder picks them (a planet is read from `planets`).
[[nodiscard]] StoryArgs story_args(int kind, int state, int subject, int timer, int target, int a, int b,
                                   const RecordTable& planets);

// Number of the story's text entry by event kind and variant.
[[nodiscard]] constexpr int news_story_entry(int kind, int variant) noexcept {
    return 4 * (kind + 2) + variant;
}

// The variant of the story of a slot, -1 = no announcement (the original's builder, static). `draw` is called for the
// kinds with a random variant and returns rnd(4) - 1.
template <typename Draw>
[[nodiscard]] constexpr int news_variant(int kind, int state, int a, Draw&& draw, bool every_end = false) {
    const auto s = [&](int s6, int s4, int s5) { return state == 6 ? s6 : state == 4 ? s4 : state == 5 ? s5 : -1; };
    switch (kind) {
        case 0:
            return a != 0 ? 1 : 0;
        case 1:
        case 3:
        case 4:
        case 5:
        case 6:
        case 10:
        case 11:
        case 12:
        case 15:
        case 18:
            return 0;
        case 2:
            return s(0, a != 0 ? 1 : -1, a < 1 ? 2 : 3);
        case 7:
            return a < 1 ? 1 : 0;
        case 8:
            return a != -1 ? 1 : 0;
        case 9:
            return s(3, -1, 2);
        case 14:
            return s(0, -1, 2);
        case 16:
            return s(0, 1, 2);
        case 17:
            return s(0, -1, 2);
        case 19:
        case 20:
        case 21:
        case 22:
            return s(0, 3, a != -1 ? 1 : 2);
        case 23:
            // The original asks for a state that never comes, so this one's end is not told, though its texts are
            // there; `every_end` (fix.events.monster_end_told) tells it (#998).
            return s(0, 3, !every_end ? -1 : a != -1 ? 1 : 2);
        case 24:
            return s(0, 1, a < 1 ? 2 : 3);
        case 25:
        case 26:
        case 27:
            return state == 5 ? 2 : state == 6 ? 3 : -1;
        case 28:
            return 0;
        case 29:
        case 32:
        case 33:
        case 34:
        case 35:
            return draw();
        case 30:
            return a < 3 ? a : 3;
        case 31:
            return a;
        default:
            return -1;  // 13 never announces
    }
}

// The items of one empire's announcement run, in slot order. Draws come in the original's order per item: the
// builder's variant draw first, then the intro line's rnd(4); the first item of the run gets the intro entries 0..3,
// the following ones 4..7. The slots are edited as the builder does (a monster's attack target is cleared).
// `every_end`: as in news_variant. `whole_numbers`: the work left at a supernova may need both values (work_left).
[[nodiscard]] std::vector<NewsItem> collect_news(RecordTable& events, const RecordTable& planets, Rng& rng,
                                                 bool broadcast = true, bool every_end = false,
                                                 bool whole_numbers = false);

// An empire that left the game in a turn: beaten, or handed over to the one it gave itself up to.
struct EmpireEnd {
    int empire = 0;
    int master = -1;  // -1: beaten
    friend bool operator==(const EmpireEnd&, const EmpireEnd&) = default;
};
// Those of the turn just played, read from its effects, in the order in which they left.
[[nodiscard]] std::vector<EmpireEnd> empires_ended(const TurnState& state);
// A colony that went with its star in the events of a turn (#2005): the news of the same turn still name its place.
struct GoneColony {
    int colony = 0;
    int planet = 0;
    friend bool operator==(const GoneColony&, const GoneColony&) = default;
};
// Those of the turn just played, read from its effects.
[[nodiscard]] std::vector<GoneColony> colonies_gone(const TurnState& state);
// The planet a story tells of when its colony is gone; nothing while the colony of the story is still there.
[[nodiscard]] std::optional<int> gone_planet(const NewsItem& item, std::span<const GoneColony> gone,
                                             const RecordTable& planets);
// Remake (#1437): the event table has one slot for beaten empires (29) and one for those that gave themselves up (34),
// so of several in one turn the original tells the last one only. This adds a story for each of the others, behind the
// one of the slot. Without a random number: the wording follows from the slot's story, so the game stays the same.
// `broadcast`: as in collect_news.
void add_empire_ends(std::vector<NewsItem>& items, std::span<const EmpireEnd> ended, bool broadcast);

// The ranking that follows the headline of kind 31 (0x21B6D): the numbers of the living empires, the best first, at
// most six; of equals the lower number first. Everybody is listed, also empires the viewer has not met. `by` = the
// slot's value: 0 production (the cost of the buildings), 1 population, 2 known technology, 3 ships by size.
inline constexpr int kRankingNews = 31;
inline constexpr std::size_t kRankedEmpires = 6;
[[nodiscard]] std::vector<int> news_ranking(const TurnState& state, const EconomyRules& economy, int by);

// ---- the announcement of an invader wave (docs/re/turn-reports.md section 3) ----

// The warning of an invader wave.
struct InvaderNotice {
    bool room = false;  // their room with a line of text; otherwise the clip
    int line = 0;       // number of the line in a language's block
};
// What the viewer is shown after the turn in which a wave was sent (nothing in any other turn). The room may appear
// only when the wave heads for a star with a colony of the viewer; draws from `rng` like the original's check.
[[nodiscard]] std::optional<InvaderNotice> invader_notice(const EmpireLayout& layout, const RecordTable& ships,
                                                          int num_ships, const RecordTable& stars,
                                                          std::int64_t stardate, std::int64_t last_wave, int viewer,
                                                          Rng& rng);

// ---- the messages of the turn summary (docs/re/turn-reports.md section 4; texts: summary_messages.hpp) ----

// Both empires get the same record of a rising; the text depends on who reads it.
[[nodiscard]] Message rising_message(int colony_planet, int rebel_empire, int rebels, int rebels_lost);
// Settlers arrived at a planet (kind 0, subtype 5): `arrived` pops, `killed` by the population limit, `blockade` = a
// blockade killed them all.
// `lost` (fix.ui.settlers_lost) stands in a byte the original does not read: its text and older programs' stay the
// same.
[[nodiscard]] Message settlers_message(int planet, int arrived, int killed, bool blockade,
                                       SettlersLost lost = SettlersLost::no);
// A ship lost in flight to the warp beast (kind 9): ship index or 0xFFFF (none), star, officer record or 0xFF, the
// officer's fate (0 killed, 1 pool, 2 other ship) and whether the viewer is the victim.
[[nodiscard]] Message beast_message(int ship, int star, int leader, int fate, bool victim);

// Whether the turn summary opens by itself for the message (docs/re/turn-reports.md section 4); `quiet_switch` is the
// settings byte that hides the minor ones.
// `sales_serious` (fix.ui.serious_reports): a ship, a building or a leader that had to go for want of money opens
// it under the quiet switch, too.
[[nodiscard]] bool message_opens_summary(const Message& m, int viewer, bool quiet_switch, bool sales_serious = false);

// The 18-byte record of the original's queue (round trip with `message_from_bytes`).
[[nodiscard]] MessageRecord message_bytes(const Message& m);
[[nodiscard]] Message message_from_bytes(const MessageRecord& b);

}  // namespace openmoo2::sim
