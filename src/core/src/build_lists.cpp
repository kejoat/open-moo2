// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's build lists: which items they may hold, their text form and the list a new colony takes.
#include "openmoo2/core/build_lists.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>

#include "openmoo2/core/log.hpp"

namespace openmoo2 {
namespace {

constexpr std::array<std::string_view, kBuildListStartCount> kStartWords{"none", "every", "rich", "poor"};
constexpr std::int16_t kColonyBase = 11;
constexpr std::int16_t kNeverBuilt = 18;  // the build check of the game refuses it always
constexpr std::string_view kTrade = "trade", kHousing = "housing", kNewColony = "new";

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r");
    return first == std::string_view::npos ? std::string_view{}
                                           : s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

// The words of `text`, split at blanks and commas.
std::vector<std::string_view> words(std::string_view text) {
    constexpr std::string_view kBetween = " ,\t\r";
    std::vector<std::string_view> out;
    while (true) {
        const auto first = text.find_first_not_of(kBetween);
        if (first == std::string_view::npos) {
            return out;
        }
        text.remove_prefix(first);
        const auto end = std::min(text.find_first_of(kBetween), text.size());
        out.push_back(text.substr(0, end));
        text.remove_prefix(end);
    }
}

std::optional<int> number(std::string_view word) {
    int n = 0;
    const char* end = word.data() + word.size();
    const auto [at, error] = std::from_chars(word.data(), end, n);
    return error == std::errc{} && at == end ? std::optional{n} : std::nullopt;
}

// An item as its word in the file (a number, or the two endless ones by name) and back.
std::string item_word(std::int16_t code) {
    return code == kListTradeGoods ? std::string{kTrade}
           : code == kListHousing  ? std::string{kHousing}
                                   : std::format("{}", code);
}

std::optional<std::int16_t> item_of(std::string_view word) {
    if (word == kTrade) {
        return kListTradeGoods;
    }
    if (word == kHousing) {
        return kListHousing;
    }
    const auto n = number(word);
    if (!n || *n < 1 || *n > kListLastBuilding || !build_list_item(static_cast<std::int16_t>(*n))) {
        return std::nullopt;
    }
    return static_cast<std::int16_t>(*n);
}

}  // namespace

bool build_list_item(std::int16_t code) noexcept {
    return endless_item(code) || (code >= 1 && code <= kListLastBuilding && code != kColonyBase && code != kNeverBuilt);
}

std::vector<std::int16_t> tidy_build_items(const std::vector<std::int16_t>& items) {
    std::vector<std::int16_t> out;
    std::optional<std::int16_t> last;
    for (const std::int16_t code : items) {
        if (endless_item(code)) {
            last = code;
        } else if (build_list_item(code) && std::ranges::find(out, code) == out.end()) {
            out.push_back(code);
        }
    }
    if (last) {
        out.push_back(*last);
    }
    return out;
}

std::string tidy_build_list_name(std::string_view name) {
    std::string out;
    for (const char c : name) {
        out += static_cast<unsigned char>(c) < 0x20 || c == 0x7F ? ' ' : c;
    }
    out = std::string{trim(out)};
    if (out.size() > kBuildListNameMax) {
        std::size_t cut = kBuildListNameMax;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0U) == 0x80U) {
            --cut;  // whole characters only
        }
        out = std::string{trim(std::string_view{out}.substr(0, cut))};
    }
    return out;
}

void assign_build_list(std::vector<BuildList>& lists, std::size_t index, BuildListStart start) {
    if (index >= lists.size()) {
        return;
    }
    for (BuildList& list : lists) {
        if (list.start == start) {
            list.start = BuildListStart::none;
        }
    }
    lists[index].start = start;
    OPENMOO2_LOG_TRACE("core", "build list {} of {} starts with: {}", index, lists.size(),
                       kStartWords[static_cast<std::size_t>(start)]);
}

const BuildList* build_list_for_new_colony(const std::vector<BuildList>& lists, int minerals) noexcept {
    constexpr int kPoor = 1, kRich = 3;
    const auto with = [&](BuildListStart start) -> const BuildList* {
        const auto it = std::ranges::find(lists, start, &BuildList::start);
        return it == lists.end() ? nullptr : &*it;
    };
    const BuildList* special = minerals >= kRich   ? with(BuildListStart::rich)
                               : minerals <= kPoor ? with(BuildListStart::poor)
                                                   : nullptr;
    // A list for rich or poor worlds goes before the one for every colony.
    return special != nullptr ? special : with(BuildListStart::every);
}

std::string format_build_list(const BuildList& list) {
    std::string items;
    for (const std::int16_t code : list.items) {
        items += item_word(code);
        items += ' ';
    }
    return std::format("{} | {}| {}", kStartWords[static_cast<std::size_t>(list.start)], items, list.name);
}

// The line form is "start | items | name"; anything wrong refuses the whole line (the caller warns).
std::optional<BuildList> parse_build_list(std::string_view text) {
    const auto first = text.find('|');
    const auto second = first == std::string_view::npos ? first : text.find('|', first + 1);
    if (second == std::string_view::npos) {
        return std::nullopt;
    }
    const auto start = std::ranges::find(kStartWords, trim(text.substr(0, first)));
    BuildList list;
    list.name = tidy_build_list_name(text.substr(second + 1));
    if (start == kStartWords.end() || list.name.empty()) {
        return std::nullopt;
    }
    list.start = static_cast<BuildListStart>(start - kStartWords.begin());
    for (const std::string_view word : words(text.substr(first + 1, second - first - 1))) {
        const auto item = item_of(word);
        if (!item) {
            return std::nullopt;
        }
        list.items.push_back(*item);
    }
    list.items = tidy_build_items(list.items);
    return list;
}

std::string format_build_wait(const BuildWait& wait) {
    std::string out = std::format("{} {}", wait.empire, wait.colony);
    for (const std::int16_t code : wait.items) {
        out += ' ';
        out += item_word(code);
    }
    if (wait.new_colony) {
        out += ' ';
        out += kNewColony;
    }
    return out;
}

std::optional<BuildWait> parse_build_wait(std::string_view line) {
    constexpr int kEmpires = 13, kColonies = 0x10000;  // the most empires a game can have
    const std::vector<std::string_view> parts = words(line);
    if (parts.size() < 3) {
        return std::nullopt;
    }
    const auto empire = number(parts[0]);
    const auto colony = number(parts[1]);
    if (!empire || !colony || *empire < 0 || *empire >= kEmpires || *colony < 0 || *colony >= kColonies) {
        return std::nullopt;
    }
    BuildWait wait{.empire = static_cast<std::uint8_t>(*empire), .colony = static_cast<std::uint16_t>(*colony)};
    if (parts.size() == 3 && parts[2] == kNewColony) {
        wait.new_colony = true;
        return wait;
    }
    for (std::size_t i = 2; i < parts.size(); ++i) {
        const auto item = item_of(parts[i]);
        if (!item) {
            return std::nullopt;
        }
        wait.items.push_back(*item);
    }
    wait.items = tidy_build_items(wait.items);
    return wait;
}

}  // namespace openmoo2
