// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Files of texts and their placeholders (texts.hpp).
#include "openmoo2/campaign/texts.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <optional>
#include <utility>

#include "checks.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::campaign {
namespace {

// "{kind:value}" or "{kind}".
struct Placeholder {
    std::string_view kind;
    std::string_view value;
};
Placeholder split(std::string_view inside) {
    const std::size_t colon = inside.find(':');
    return colon == std::string_view::npos ? Placeholder{inside, {}}
                                           : Placeholder{inside.substr(0, colon), inside.substr(colon + 1)};
}

std::optional<int> number_of(std::string_view s) {
    int n = 0;
    const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), n);
    constexpr int kHighest = 999;
    if (s.empty() || error != std::errc{} || end != s.data() + s.size() || n < 0 || n > kHighest) {
        return std::nullopt;
    }
    return n;
}

std::string named(const std::function<std::string(int)>& name, int number) {
    std::string out = name ? name(number) : std::string{};
    return out.empty() ? std::to_string(number) : out;
}

// What is named by a number, and the highest number that is one: behind it stand other words of the game.
struct Numbered {
    std::string_view kind;
    int highest;
};
constexpr std::array<Numbered, 6> kNumbered{
    {{"race", 12}, {"race_dat", 12}, {"leader", 66}, {"technology", 211}, {"building", 48}, {"star", 828}}};
constexpr std::array<std::string_view, 3> kWithId{"place", "empire", "counter"};
constexpr std::array<std::string_view, 2> kAlone{"ruler", "player_race"};

bool is_known(const Placeholder& p) {
    const auto in = [&](const auto& list) { return std::ranges::find(list, p.kind) != list.end(); };
    const auto numbered = std::ranges::find(kNumbered, p.kind, &Numbered::kind);
    const std::optional<int> number = numbered == kNumbered.end() ? std::nullopt : number_of(p.value);
    return (number && *number <= numbered->highest) || (in(kWithId) && !p.value.empty()) ||
           (in(kAlone) && p.value.empty());
}

// Calls `f(inside)` for every "{...}"; the text between them goes to `plain`.
template <class Plain, class Inside>
void each_placeholder(std::string_view text, Plain&& plain, Inside&& f) {
    constexpr std::size_t kLongest = 60;
    while (!text.empty()) {
        const std::size_t open = text.find('{');
        const std::size_t close = open == std::string_view::npos ? open : text.find('}', open);
        if (close == std::string_view::npos || close - open > kLongest) {
            const std::size_t upto = open == std::string_view::npos ? text.size() : open + 1;
            plain(text.substr(0, upto));
            text.remove_prefix(upto);
            continue;
        }
        plain(text.substr(0, open));
        f(text.substr(open + 1, close - open - 1));
        text.remove_prefix(close + 1);
    }
}

// Whether {place:x}, {empire:x} or {counter:x} names something the text cannot know at this station: a map knows its
// own places and empires, an ending those of the map before it. `station` = null for a text of the whole campaign.
bool leads_nowhere(const Campaign& campaign, const Station* station, const Placeholder& p) {
    if (p.kind == "counter") {
        return std::ranges::find(campaign.variables, p.value, &Variable::id) == campaign.variables.end();
    }
    if (p.kind != "place" && p.kind != "empire") {
        return false;
    }
    const auto has = [&](const Station& s) {
        return p.kind == "place" ? place_star(s.map, p.value) >= 0 : empire_number(s.map, p.value) >= 0;
    };
    if (station == nullptr || station->kind == StationKind::map) {
        return station == nullptr || !has(*station);
    }
    return std::ranges::none_of(campaign.stations, [&](const Station& s) {
        return has(s) && std::ranges::find(s.map.links, station->id, &Link::to) != s.map.links.end();
    });
}

// The value of a known placeholder, nothing when it cannot be told here.
std::optional<std::string> value_of(const Placeholder& p, const TextContext& c) {
    static const NameSource kNobody{};
    const NameSource& names = c.names != nullptr ? *c.names : kNobody;
    const int number = number_of(p.value).value_or(-1);
    if (p.kind == "race") {
        return named(names.race, number);
    }
    if (p.kind == "race_dat") {  // the German dative plural (#1051)
        return named(names.race_dative ? names.race_dative : names.race, number);
    }
    if (p.kind == "leader") {
        return named(names.leader, number);
    }
    if (p.kind == "technology") {
        return named(names.technology, number);
    }
    if (p.kind == "building") {
        return named(names.building, number);
    }
    if (p.kind == "star") {
        return named(names.star, number);
    }
    if (p.kind == "ruler") {
        return names.ruler;
    }
    if (p.kind == "player_race") {
        return names.player_race;
    }
    if (p.kind == "counter" && c.campaign != nullptr && c.variables != nullptr) {
        const auto& all = c.campaign->variables;
        const auto found = std::ranges::find(all, p.value, &Variable::id);
        const auto at = static_cast<std::size_t>(found - all.begin());
        return at < c.variables->size() ? std::optional{std::to_string((*c.variables)[at])} : std::nullopt;
    }
    if (p.kind == "empire" && c.map != nullptr) {
        const int e = empire_number(*c.map, p.value);
        return e < 0 ? std::nullopt : std::optional{named(names.empire, e)};
    }
    return std::nullopt;
}

}  // namespace

void Texts::read(std::string_view language, std::string_view json, std::string_view file,
                 std::vector<Problem>& problems) {
    const std::size_t before = problems.size();
    const auto problem = [&](std::uint32_t line, std::string text) {
        if (room_for(problems, false)) {
            problems.push_back({.file = std::string{file}, .line = line, .text = std::move(text)});
        }
    };
    if (!is_language(language)) {
        problem(0, "the name of the file must be a language like en.json or pt-BR.json");
        return;
    }
    if (json.size() > kMaxTextFile) {
        problem(0, std::format("the file has {} bytes, at most {} are allowed", json.size(), kMaxTextFile));
        return;
    }
    const JsonParseResult parsed = parse_json(json);
    if (!parsed.value || !parsed.value->is_object()) {
        problem(parsed.error_line, parsed.value ? "the file must be one object { \"key\": \"text\" }" : parsed.error);
        return;
    }
    if (parsed.value->members.size() > kMaxTexts) {
        problem(0, std::format("{} texts, at most {} are allowed", parsed.value->members.size(), kMaxTexts));
        return;
    }
    List list;
    std::map<std::string, std::uint32_t, std::less<>> lines;
    for (const JsonMember& m : parsed.value->members) {
        if (!is_text_key(m.key)) {
            problem(m.value.line, std::format("the key \"{}\" must have small letters, digits, _ and dots only",
                                              log::untrusted(m.key, 60)));
        } else if (!m.value.is_string() || utf8_length(m.value.string) > kMaxTextLength) {
            problem(m.value.line, std::format("{} must be a text of at most {} characters", m.key, kMaxTextLength));
        } else if (std::ranges::any_of(m.value.string, [](char c) {
                       return (static_cast<unsigned char>(c) < 0x20U && c != '\n') || c == 0x7F;
                   })) {
            problem(m.value.line,
                    std::format("{} contains a control character; only the line break \\n is allowed", m.key));
        } else {
            list.emplace(m.key, m.value.string);
            lines.emplace(m.key, m.value.line);
        }
    }
    if (problems.size() == before) {
        languages_[std::string{language}] = std::move(list);
        lines_[std::string{language}] = std::move(lines);
    }
}

void Texts::set(std::string_view language, std::string_view key, std::string text) {
    languages_[std::string{language}][std::string{key}] = std::move(text);
}

bool Texts::has(std::string_view key, std::string_view language) const {
    const auto list = languages_.find(language);
    return list != languages_.end() && list->second.contains(key);
}

std::uint32_t Texts::line(std::string_view key, std::string_view language) const {
    const auto list = lines_.find(language);
    if (list == lines_.end()) {
        return 0;
    }
    const auto at = list->second.find(key);
    return at == list->second.end() ? 0 : at->second;
}

std::string star_name_fault(std::string_view name) {
    constexpr std::string_view kUmlautSigns = "][{}$#|";
    constexpr std::array<std::string_view, 7> kUmlauts{"\u00C4", "\u00D6", "\u00DC", "\u00E4",
                                                       "\u00F6", "\u00FC", "\u00DF"};
    if (name.empty() || name.front() == ' ' || name.back() == ' ') {
        return "is empty or has a blank at an end";
    }
    std::size_t letters = 0;
    for (std::size_t i = 0; i < name.size(); ++letters) {
        const char c = name[i];
        if (c >= 0x20 && c < 0x7F) {
            if (kUmlautSigns.find(c) != std::string_view::npos) {
                return std::format("has the character {}, which the game's fonts do not have in every language", c);
            }
            ++i;
        } else if (std::ranges::find(kUmlauts, name.substr(i, 2)) != kUmlauts.end()) {
            i += 2;
        } else {
            return "has a character that the game's fonts do not have; possible are letters, digits, simple signs and "
                   "the "
                   "German umlauts";
        }
    }
    return letters > kStarNameLetters
               ? std::format("has {} characters, a star has room for {}", letters, kStarNameLetters)
               : std::string{};
}

std::string Texts::find(std::string_view key, std::string_view language) const {
    for (const std::string_view wanted : {language, std::string_view{default_}}) {
        if (const auto list = languages_.find(wanted); list != languages_.end()) {
            if (const auto text = list->second.find(key); text != list->second.end()) {
                return text->second;
            }
        }
    }
    return std::string{key};
}

void check_texts(const Campaign& campaign, const Texts& texts, std::vector<Problem>& problems) {
    const auto problem = [&](Problem p) {
        if (room_for(problems, p.warning)) {
            problems.push_back(std::move(p));
        }
    };
    // The names of places go into the stars of the map.
    for (const Station& s : campaign.stations) {
        for (const Place& p : s.map.places) {
            for (const std::string& language : campaign.languages) {
                if (p.name.empty() || !texts.has(p.name, language)) {
                    continue;  // missing texts are told below
                }
                const std::string name = texts.find(p.name, language);
                if (const std::string fault = star_name_fault(name); !fault.empty()) {
                    problem({.file = std::format("text/{}.json", language),
                             .line = texts.line(p.name, language),
                             .station = s.id,
                             .text = std::format("the name \"{}\" of the place {} ({}) {}", log::untrusted(name, 60),
                                                 p.id, p.name, fault)});
                }
            }
        }
    }
    // The names of ships and rulers are cut to what their fields hold.
    const auto long_name = [&](const std::string& key, std::size_t longest, std::string_view station) {
        for (const std::string& language : campaign.languages) {
            const std::size_t letters = texts.has(key, language) ? utf8_length(texts.find(key, language)) : 0;
            if (letters > longest) {
                problem({.warning = true,
                         .file = std::format("text/{}.json", language),
                         .line = texts.line(key, language),
                         .station = std::string{station},
                         .text = std::format("the name {} has {} characters, only the first {} are shown", key, letters,
                                             longest)});
            }
        }
    };
    long_name(campaign.ruler, kRulerLetters, {});
    for (const Station& s : campaign.stations) {
        for (const Empire& e : s.map.empires) {
            long_name(e.ruler, kRulerLetters, s.id);
        }
        for (const Design& d : s.map.designs) {
            long_name(d.name, static_cast<std::size_t>(sim::kDesignNameMax), s.id);
        }
    }
    for (const TextUse& use : used_texts(campaign)) {
        for (const std::string& language : campaign.languages) {
            const std::string file = std::format("text/{}.json", language);
            if (!texts.has(use.key, language)) {
                const bool needed = language == campaign.default_language;
                problem({.warning = !needed,
                         .file = file,
                         .station = use.station,
                         .text = std::format("the text {} is missing{}", use.key,
                                             needed ? "" : "; the one of the default language is shown")});
            }
        }
    }
    // The placeholders, for every station that shows the text.
    const auto placeholders = [&](const TextUse& use, const Station* station) {
        for (const std::string& language : campaign.languages) {
            if (!texts.has(use.key, language)) {
                continue;
            }
            std::vector<std::string> unknown;
            each_placeholder(
                texts.find(use.key, language), [](std::string_view) {},
                [&](std::string_view inside) {
                    if (const Placeholder p = split(inside); !is_known(p) || leads_nowhere(campaign, station, p)) {
                        unknown.emplace_back(inside);
                    }
                });
            for (const std::string& name : unknown) {
                problem({.warning = true,
                         .file = std::format("text/{}.json", language),
                         .station = use.station,
                         .text = std::format("the text {} has the unknown placeholder {{{}}}", use.key,
                                             log::untrusted(name, 60))});
            }
        }
    };
    for (const TextUse& use : used_texts(campaign)) {
        if (use.station.empty()) {
            placeholders(use, nullptr);
        }
    }
    for (const Station& s : campaign.stations) {
        for (const TextUse& use : station_texts(s)) {
            placeholders(use, &s);
        }
    }
}

std::string fill_placeholders(std::string_view text, const TextContext& context) {
    std::string out;
    each_placeholder(
        text, [&](std::string_view plain) { out += plain; },
        [&](std::string_view inside) {
            const Placeholder p = split(inside);
            const auto value = is_known(p) ? value_of(p, context) : std::nullopt;
            out += value ? *value : std::format("{{{}}}", inside);
        });
    return out;
}

std::vector<std::string> unknown_placeholders(std::string_view text) {
    std::vector<std::string> out;
    each_placeholder(
        text, [](std::string_view) {},
        [&](std::string_view inside) {
            if (!is_known(split(inside))) {
                out.emplace_back(inside);
            }
        });
    return out;
}

std::string say(const Texts& texts, std::string_view key, const TextContext& context) {
    // {place:id} needs the author's names of places, so it is filled here first.
    const std::string raw = texts.find(key, context.language);
    std::string out;
    each_placeholder(
        raw, [&](std::string_view plain) { out += plain; },
        [&](std::string_view inside) {
            const Placeholder p = split(inside);
            const bool place = p.kind == "place" && context.map != nullptr && place_star(*context.map, p.value) >= 0;
            out +=
                place ? place_name(texts, p.value, context) : fill_placeholders(std::format("{{{}}}", inside), context);
        });
    return out;
}

std::string place_name(const Texts& texts, std::string_view id, const TextContext& context) {
    if (context.map == nullptr) {
        return std::string{id};
    }
    const auto place = std::ranges::find(context.map->places, id, &Place::id);
    if (place == context.map->places.end()) {
        return std::string{id};
    }
    if (!place->name.empty() && (context.names == nullptr || !context.names->place_star)) {
        return texts.find(place->name, context.language);
    }
    return context.names != nullptr ? named(context.names->place_star, place->star) : std::to_string(place->star);
}

}  // namespace openmoo2::campaign
