// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The message log of the Remake (#293, docs/design/message-log.md): everything that happened to one empire in a turn,
// with its kind and place, kept for the last turns. The same events decide where "run turns" stops (#294). Pure data:
// no rule, no random draw. It is saved in the Remake's own save format only (section `mlog`).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace openmoo2 {

// The kinds a player filters by. The order is the order of the filter row and of the file.
enum class EventKind : std::uint8_t {
    colony,     // colonies: growth, loss, scrapped buildings, the treasury, a colony that builds nothing
    research,   // a finished field, a technology found
    fleet,      // fleets and battles: arrivals, ships of others near a colony, losses
    spy,        // what the spies did
    diplomacy,  // what other empires said, treaties
    leader,     // officers and rulers
    event,      // random events, monsters, invaders, the end of the game
};
inline constexpr std::size_t kEventKindCount = 7;
inline constexpr std::uint8_t kAllEventKinds = 0x7F;  // the filter that shows everything

// What a click on a message goes to.
enum class EventPlace : std::uint8_t {
    none,
    star,    // number = the star
    colony,  // number = the colony slot
    fleet,   // number = the slot of the fleet's first ship
    empire,  // number = the empire
};

struct TurnEvent {
    EventKind kind = EventKind::event;
    std::int32_t turn = 0;  // the stardate x 10 after the turn minus the first stardate: turn 1 = the first turn end
    EventPlace place = EventPlace::none;
    std::int32_t number = 0;
    std::string text{};  // UTF-8, as the windows after the turn word it
    // What stays when the rules give `number` to another record (#1144): the planet of a colony, the star of a fleet
    // and the empire it belongs to. -1 = not known (a line of a save of before, any other place).
    std::int32_t anchor = -1;
    std::int32_t owner = -1;
    // Names in the text that somebody gave (UTF-8: a ship, an officer, a star) and that a thing of the game has, too: a
    // mod's own name for the thing must not get into them, also when the ship is long gone (#2503).
    std::vector<std::string> typed{};
    std::uint64_t report = 0;  // game and window number between computers, never saved
    friend bool operator==(const TurnEvent&, const TurnEvent&) = default;
};

inline constexpr std::size_t kLogLimitMin = 50;
inline constexpr std::size_t kLogLimitMax = 2000;
inline constexpr std::size_t kLogLimitDefault = 500;
inline constexpr std::size_t kEventTextMax = 240;  // bytes kept of a text (a line of the save stays short)

[[nodiscard]] std::string_view event_kind_key(EventKind kind) noexcept;  // "colony", "research", ...
[[nodiscard]] std::optional<EventKind> event_kind_from_key(std::string_view key) noexcept;
// The one-letter sign of the filter row and of a message line, and the name of the kind.
[[nodiscard]] char event_kind_sign(EventKind kind, bool german) noexcept;
[[nodiscard]] std::string_view event_kind_name(EventKind kind, bool german) noexcept;

// One line of the save: `turn kind place number text` separated by blanks, the text last (it may hold blanks, never a
// line break). The text is cut at kEventTextMax bytes on a character border.
[[nodiscard]] std::string event_to_line(const TurnEvent& event);
// A text longer than kEventTextMax in parts that each fit, broken after a comma or at a blank; the later ones begin
// with "... ". One part for a text that fits (#1843). MessageLog::add stores a long message as these parts.
[[nodiscard]] std::vector<std::string> message_parts(std::string_view text);
// nullopt for a line that is not one (the reader skips it and goes on).
[[nodiscard]] std::optional<TurnEvent> event_from_line(std::string_view line);
// What stays of the place, a line of its own right after the message: `at <planet>` for a colony, `at <star> <empire>`
// for a fleet; empty when there is nothing. A program of before skips it and keeps the message.
[[nodiscard]] std::string anchor_to_line(const TurnEvent& event);
// The typed names, one more line after that: `names <bytes> <name>` for each, a blank between; empty when there is
// none. A program of before skips it, too.
[[nodiscard]] std::string typed_to_line(const TurnEvent& event);

class MessageLog {
public:
    explicit MessageLog(std::size_t limit = kLogLimitDefault) noexcept : limit_(clamp_limit(limit)) {}

    // The oldest messages go when there are more than `limit`.
    void add(TurnEvent event);
    void set_limit(std::size_t limit);
    void clear() noexcept { events_.clear(); }
    [[nodiscard]] bool empty() const noexcept { return events_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return events_.size(); }
    [[nodiscard]] std::size_t limit() const noexcept { return limit_; }
    [[nodiscard]] std::span<const TurnEvent> events() const noexcept { return events_; }  // oldest first

    // Oldest first. Only the copies between computers carry report numbers.
    [[nodiscard]] std::vector<std::string> to_lines(bool network = false) const;
    [[nodiscard]] static MessageLog from_lines(std::span<const std::string> lines, std::size_t limit,
                                               std::size_t* skipped = nullptr, bool network = false);

    // What the window shows: the newest first, only the kinds in `mask` (bit k = EventKind k).
    [[nodiscard]] std::vector<TurnEvent> newest_first(std::uint8_t mask = kAllEventKinds) const;

    // The (owner, star) of the foreign fleets seen at the viewer's colonies after the last turn, kept to tell a fleet
    // that is new from one that stays (not saved: a load notes those that are there, docs/design/message-log.md).
    std::vector<std::pair<std::uint8_t, std::uint16_t>> seen_fleets{};

    friend bool operator==(const MessageLog& a, const MessageLog& b) { return a.events_ == b.events_; }

private:
    static std::size_t clamp_limit(std::size_t limit) noexcept {
        return limit < kLogLimitMin ? kLogLimitMin : (limit > kLogLimitMax ? kLogLimitMax : limit);
    }
    std::size_t limit_;
    std::vector<TurnEvent> events_{};
};

}  // namespace openmoo2
