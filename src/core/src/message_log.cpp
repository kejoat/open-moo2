// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's message log of turn events: kinds, text lines and a limited list.
#include "openmoo2/core/message_log.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2 {
namespace {

// Key in the file, list sign and name of every kind, in both languages.
struct KindInfo {
    std::string_view key;
    char sign_en;
    char sign_de;
    std::string_view name_en;
    std::string_view name_de;
};

constexpr std::array<KindInfo, kEventKindCount> kKinds{{
    {"colony", 'C', 'K', "Colonies", "Kolonien"},
    {"research", 'R', 'W', "Research", "Forschung"},
    {"fleet", 'F', 'F', "Fleets and battles", "Flotten und Kämpfe"},
    {"spy", 'S', 'S', "Spies", "Spione"},
    {"diplomacy", 'D', 'D', "Diplomacy", "Diplomatie"},
    {"leader", 'L', 'A', "Leaders", "Anführer"},
    {"event", 'E', 'E', "Events", "Ereignisse"},
}};

constexpr std::string_view kAnchorWord = "at ";  // no message begins like that: they begin with a number
constexpr std::string_view kNamesWord = "names ";
constexpr std::size_t kMostTyped = 8, kLongestTyped = 60;  // of one message, and bytes of a name
constexpr std::array<std::string_view, 5> kPlaceKeys{"none", "star", "colony", "fleet", "empire"};

// Cuts `text` at `max` bytes without splitting a UTF-8 character.
std::string cut(std::string_view text, std::size_t max) {
    if (text.size() > max) {
        std::size_t end = max;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
            --end;
        }
        text = text.substr(0, end);
    }
    return std::string{text};
}

// The next word of a line as a number, or as it is.
bool read_int(std::string_view& rest, std::int32_t& out) {
    const std::size_t blank = rest.find(' ');
    const std::string_view word = rest.substr(0, blank);
    const auto [end, ec] = std::from_chars(word.data(), word.data() + word.size(), out);
    if (word.empty() || ec != std::errc{} || end != word.data() + word.size()) {
        return false;
    }
    rest = blank == std::string_view::npos ? std::string_view{} : rest.substr(blank + 1);
    return true;
}

std::string_view read_word(std::string_view& rest) {
    const std::size_t blank = rest.find(' ');
    const std::string_view word = rest.substr(0, blank);
    rest = blank == std::string_view::npos ? std::string_view{} : rest.substr(blank + 1);
    return word;
}

// Reads an `at` line into the message before it; false when it does not fit to it.
bool read_anchor(std::string_view line, TurnEvent& event) {
    std::int32_t anchor = -1;
    std::int32_t owner = -1;
    line.remove_prefix(kAnchorWord.size());
    const bool fleet = event.place == EventPlace::fleet;
    if ((!fleet && event.place != EventPlace::colony) || !read_int(line, anchor) || anchor < 0 ||
        (fleet && (!read_int(line, owner) || owner < 0)) || !line.empty()) {
        return false;
    }
    event.anchor = anchor;
    event.owner = owner;
    return true;
}

// Reads a `names` line into the message before it; false when it is none.
bool read_typed(std::string_view line, TurnEvent& event) {
    std::vector<std::string> names;
    line.remove_prefix(kNamesWord.size());
    while (!line.empty()) {
        std::int32_t length = 0;
        if (names.size() == kMostTyped || !read_int(line, length) || length <= 0 ||
            static_cast<std::size_t>(length) > std::min(line.size(), kLongestTyped)) {
            return false;
        }
        names.emplace_back(line.substr(0, static_cast<std::size_t>(length)));
        line.remove_prefix(static_cast<std::size_t>(length));
        if (!line.empty()) {
            if (line.front() != ' ' || line.size() == 1) {
                return false;
            }
            line.remove_prefix(1);
        }
    }
    event.typed = std::move(names);
    return !event.typed.empty();
}

}  // namespace

std::string_view event_kind_key(EventKind kind) noexcept {
    return kKinds[static_cast<std::size_t>(kind)].key;
}

std::optional<EventKind> event_kind_from_key(std::string_view key) noexcept {
    for (std::size_t i = 0; i < kKinds.size(); ++i) {
        if (kKinds[i].key == key) {
            return static_cast<EventKind>(i);
        }
    }
    return std::nullopt;
}

char event_kind_sign(EventKind kind, bool german) noexcept {
    const KindInfo& k = kKinds[static_cast<std::size_t>(kind)];
    return german ? k.sign_de : k.sign_en;
}

std::string_view event_kind_name(EventKind kind, bool german) noexcept {
    const KindInfo& k = kKinds[static_cast<std::size_t>(kind)];
    return german ? k.name_de : k.name_en;
}

std::string event_to_line(const TurnEvent& event) {
    std::string text = cut(event.text, kEventTextMax);
    for (char& c : text) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) {
            c = ' ';
        }
    }
    return std::format("{} {} {} {} {}", event.turn, event_kind_key(event.kind),
                       kPlaceKeys[static_cast<std::size_t>(event.place)], event.number, text);
}

std::optional<TurnEvent> event_from_line(std::string_view line) {
    TurnEvent event;
    std::string_view rest = line;
    if (!read_int(rest, event.turn)) {
        return std::nullopt;
    }
    const auto kind = event_kind_from_key(read_word(rest));
    if (!kind) {
        return std::nullopt;
    }
    event.kind = *kind;
    const std::string_view place = read_word(rest);
    const auto found = std::ranges::find(kPlaceKeys, place);
    if (found == kPlaceKeys.end() || !read_int(rest, event.number)) {
        return std::nullopt;
    }
    event.place = static_cast<EventPlace>(found - kPlaceKeys.begin());
    event.text = cut(rest, kEventTextMax);
    return event;
}

std::string anchor_to_line(const TurnEvent& event) {
    if (event.anchor >= 0 && event.place == EventPlace::colony) {
        return std::format("{}{}", kAnchorWord, event.anchor);
    }
    if (event.anchor >= 0 && event.owner >= 0 && event.place == EventPlace::fleet) {
        return std::format("{}{} {}", kAnchorWord, event.anchor, event.owner);
    }
    return {};
}

std::string typed_to_line(const TurnEvent& event) {
    std::string out;
    std::size_t count = 0;
    for (const std::string& name : event.typed) {
        const bool plain = std::ranges::none_of(
            name, [](char c) { return static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) == 0x7F; });
        if (!name.empty() && name.size() <= kLongestTyped && plain && count < kMostTyped) {
            out += std::format("{}{} {}", count == 0 ? kNamesWord : " ", name.size(), name);
            ++count;
        }
    }
    return out;
}

std::vector<std::string> message_parts(std::string_view text) {
    constexpr std::string_view kGoesOn = "... ";
    std::vector<std::string> parts;
    std::string rest{text};
    std::string_view lead{};
    while (lead.size() + rest.size() > kEventTextMax) {
        const std::size_t room = kEventTextMax - lead.size();
        // After the last comma that still fits, else at the last blank, if that leaves no tiny part; else mid-word.
        std::size_t end = rest.rfind(", ", room - 1);
        if (end != std::string::npos) {
            ++end;
        }
        if (end == std::string::npos || end < room / 2) {
            end = rest.rfind(' ', room);
        }
        std::string part = end == std::string::npos || end < room / 2 ? cut(rest, room) : rest.substr(0, end);
        rest.erase(0, part.size());
        rest.erase(0, std::min(rest.find_first_not_of(' '), rest.size()));
        parts.push_back(std::string{lead} + part);
        lead = kGoesOn;
    }
    if (parts.empty() || !rest.empty()) {
        parts.push_back(std::string{lead} + rest);
    }
    return parts;
}

void MessageLog::add(TurnEvent event) {
    std::vector<std::string> parts = message_parts(event.text);
    // The last part first: the window shows the newest first, so the parts read from the top down.
    for (auto part = parts.rbegin(); part != parts.rend(); ++part) {
        event.text = std::move(*part);
        events_.push_back(event);
    }
    if (events_.size() > limit_) {
        events_.erase(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(events_.size() - limit_));
    }
}

void MessageLog::set_limit(std::size_t limit) {
    limit_ = clamp_limit(limit);
    if (events_.size() > limit_) {
        events_.erase(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(events_.size() - limit_));
    }
}

std::vector<std::string> MessageLog::to_lines(bool network) const {
    std::vector<std::string> lines;
    lines.reserve(events_.size());
    for (const TurnEvent& e : events_) {
        lines.push_back(event_to_line(e));
        if (network && e.report != 0) {
            lines.push_back(std::format("report {}", e.report));
        }
        if (std::string anchor = anchor_to_line(e); !anchor.empty()) {
            lines.push_back(std::move(anchor));
        }
        if (std::string typed = typed_to_line(e); !typed.empty()) {
            lines.push_back(std::move(typed));
        }
    }
    return lines;
}

MessageLog MessageLog::from_lines(std::span<const std::string> lines, std::size_t limit, std::size_t* skipped,
                                  bool network) {
    MessageLog log(limit);
    std::size_t bad = 0;
    bool message_before = false;  // the line before was a message: an `at` line belongs to it
    bool names_may_come = false;  // that or its `at` line: a `names` line belongs to the message
    for (const std::string& line : lines) {
        if (network && line.starts_with("report ")) {
            std::uint64_t number = 0;
            const auto* end = line.data() + line.size();
            const auto [last, ec] = std::from_chars(line.data() + 7, end, number);
            if (message_before && ec == std::errc{} && last == end && number && !log.events_.back().report) {
                log.events_.back().report = number;
            } else {
                ++bad;
            }
            continue;
        }
        if (line.starts_with(kAnchorWord)) {
            bad += message_before && read_anchor(line, log.events_.back()) ? 0U : 1U;
            message_before = false;
            continue;
        }
        if (line.starts_with(kNamesWord)) {
            bad += names_may_come && read_typed(line, log.events_.back()) ? 0U : 1U;
            message_before = names_may_come = false;
            continue;
        }
        auto event = event_from_line(line);
        message_before = names_may_come = event.has_value();
        if (event) {
            log.add(std::move(*event));
        } else {
            ++bad;
        }
    }
    if (skipped != nullptr) {
        *skipped = bad;
    }
    OPENMOO2_LOG_DEBUG("core", "message log read: {} messages of {} lines, {} skipped", log.size(), lines.size(), bad);
    return log;
}

std::vector<TurnEvent> MessageLog::newest_first(std::uint8_t mask) const {
    std::vector<TurnEvent> out;
    for (auto it = events_.rbegin(); it != events_.rend(); ++it) {
        if (((static_cast<unsigned>(mask) >> static_cast<unsigned>(it->kind)) & 1U) != 0) {
            out.push_back(*it);
        }
    }
    return out;
}

}  // namespace openmoo2
