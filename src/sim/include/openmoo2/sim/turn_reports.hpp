// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the original tells the player after a turn (docs/re/turn-reports.md, issue #225): the news items of the random
// events (choice of the text entry and the draws that go with it) and the messages of the turn summary (which text and
// which values a record gets). Pure integer code; texts never appear: an item names a text entry, a message names an
// R string number and its values, the caller reads the player's own data.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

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

[[nodiscard]] constexpr int news_story_entry(int kind, int variant) noexcept {
    return 4 * (kind + 2) + variant;
}

// The variant of the story of a slot, -1 = no announcement (the original's builder, static). `draw` is called for the
// kinds with a random variant and returns rnd(4) - 1.
template <typename Draw>
[[nodiscard]] constexpr int news_variant(int kind, int state, int a, Draw&& draw) {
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
        case 23:
            return s(0, 3, a != -1 ? 1 : 2);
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
[[nodiscard]] std::vector<NewsItem> collect_news(RecordTable& events, const RecordTable& planets, Rng& rng);

// ---- the messages of the turn summary (docs/re/turn-reports.md section 4) ----

inline constexpr int kMessageBytes = 18;

struct Message {
    int kind = 0;            // byte 0
    int priority = 0;        // byte 1
    std::array<int, 6> f{};  // bytes 2..7 as read by the kind (see the constructors)
    friend bool operator==(const Message&, const Message&) = default;
};

enum class ArgKind : std::uint8_t { number, planet, race_of_empire, ship, ship_owner_race, star, leader };
struct MessageArg {
    ArgKind kind{};
    int value = 0;
    friend bool operator==(const MessageArg&, const MessageArg&) = default;
};
struct MessageLine {
    int r_string = 0;  // R string number of the format
    std::vector<MessageArg> args{};
    bool append = false;  // joined to the previous line's text (the original appends it)
    friend bool operator==(const MessageLine&, const MessageLine&) = default;
};

// Message kinds of this issue. `viewer` is the empire that reads the list.
// Both empires get the same record of a rising; the text depends on who reads it. Byte layouts: f[0..5] = bytes 2..7.
[[nodiscard]] Message rising_message(int colony_planet, int rebel_empire, int rebels, int rebels_lost);
// Settlers arrived at a planet (kind 0, subtype 5): `arrived` pops, `killed` by the population limit, `blockade` = a
// blockade killed them all.
[[nodiscard]] Message settlers_message(int planet, int arrived, int killed, bool blockade);
// A ship lost in flight to the warp beast (kind 9): ship index or 0xFFFF (none), star, officer record or 0xFF, the
// officer's fate (0 killed, 1 pool, 2 other ship) and whether the viewer is the victim.
[[nodiscard]] Message beast_message(int ship, int star, int leader, int fate, bool victim);

// The text lines of a message for `viewer` (empire number).
[[nodiscard]] std::vector<MessageLine> message_lines(const Message& m, int viewer);

// Whether the turn summary opens by itself for the message (docs/re/turn-reports.md section 4); `quiet_switch` is the
// settings byte that hides the minor ones.
[[nodiscard]] bool message_opens_summary(const Message& m, int viewer, bool quiet_switch);

// The 18-byte record of the original's queue (round trip with `message_from_bytes`).
[[nodiscard]] std::array<std::uint8_t, kMessageBytes> message_bytes(const Message& m);
[[nodiscard]] Message message_from_bytes(const std::array<std::uint8_t, kMessageBytes>& b);

}  // namespace openmoo2::sim
