// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Files of texts and their placeholders (texts.hpp).
#include "openmoo2/campaign/texts.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <utility>

#include "checks.hpp"
#include "openmoo2/core/font_letters.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/json_words.hpp"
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

// What is named by a number, and the numbers that are one: behind the highest stand other words of the game, and a
// technology and a building with the number 0 are none (#3001).
struct Numbered {
    std::string_view kind;
    int lowest;
    int highest;
};
constexpr std::array<Numbered, 6> kNumbered{{{"race", 0, 12},
                                             {"race_dat", 0, 12},
                                             {"leader", 0, 66},
                                             {"technology", 1, 211},
                                             {"building", 1, 48},
                                             {"star", 0, 828}}};
constexpr std::array<std::string_view, 3> kWithId{"place", "empire", "counter"};
constexpr std::array<std::string_view, 3> kAlone{"ruler", "player_race", "date"};

bool is_known(const Placeholder& p) {
    const auto in = [&](const auto& list) { return std::ranges::find(list, p.kind) != list.end(); };
    const auto numbered = std::ranges::find(kNumbered, p.kind, &Numbered::kind);
    const std::optional<int> number = numbered == kNumbered.end() ? std::nullopt : number_of(p.value);
    return (number && *number >= numbered->lowest && *number <= numbered->highest) ||
           (in(kWithId) && !p.value.empty()) || (in(kAlone) && p.value.empty());
}

// Calls `f(inside)` for every "{...}"; the text between them goes to `plain`.
template <class Plain, class Inside>
void each_placeholder(std::string_view text, Plain&& plain, Inside&& f) {
    constexpr std::size_t kLongest = 60;
    while (!text.empty()) {
        const std::size_t open = text.find('{');
        // Looked for only as far as a placeholder may be long.
        const std::size_t length = open == std::string_view::npos ? open : text.substr(open, kLongest + 1).find('}');
        const std::size_t close = length == std::string_view::npos ? length : open + length;
        if (close == std::string_view::npos) {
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

thread_local std::size_t gathered = 0;   // scene_names_gathered()
thread_local std::size_t looked_up = 0;  // names_looked_up()

// The places, the empires and the date a text can name at a station: a map knows its own, every other station those
// that all maps right before it have, also with sequences and choices between them.
struct Known {
    std::set<std::string_view> places{}, empires{};
    bool date = false;
    [[nodiscard]] bool has(const Placeholder& p) const {
        ++looked_up;
        return p.kind == "date" ? date : (p.kind == "place" ? places : empires).contains(p.value);
    }
};
Known known_on(const Map& map) {
    Known out;
    out.date = true;
    for (const Place& p : map.places) {
        out.places.insert(p.id);
    }
    for (const Empire& e : map.empires) {
        out.empires.insert(e.id);
    }
    return out;
}
// For every station by its id. One that a run may come to without a map before it knows nothing.
class KnownNames {
public:
    explicit KnownNames(const Campaign& campaign) {
        for (const Station& s : campaign.stations) {
            for (const Way& way : ways_of(s)) {
                before_[way.to].push_back(&s);
            }
        }
        const auto first = [&](std::string_view id) {
            const Station* const s = campaign.station(id);
            if (s != nullptr && s->kind != StationKind::map) {
                known_[id] = {};
            }
        };
        first(campaign.start);
        for (const Link& way : campaign.start_ways) {
            first(way.to);
        }
        for (const Station& s : campaign.stations) {
            (void)at(s);
        }
    }
    [[nodiscard]] const std::map<std::string_view, Known>& all() const noexcept { return known_; }

private:
    // Stations nobody reaches may go round in a ring (only a warning): one that is on the way already knows nothing,
    // so this ends. It goes as deep as there are stations at most (kMaxStations).
    const Known& at(const Station& s) {
        if (const auto found = known_.find(s.id); found != known_.end()) {
            return found->second;
        }
        known_[s.id] = {};  // on the way
        Known names;
        if (s.kind == StationKind::map) {
            names = known_on(s.map);
        } else if (const auto from = before_.find(s.id); from != before_.end()) {
            names = at(*from->second.front());
            for (const Station* const other : from->second) {
                const Known& there = at(*other);
                names.date = names.date && there.date;
                std::erase_if(names.places, [&](std::string_view id) { return !there.places.contains(id); });
                std::erase_if(names.empires, [&](std::string_view id) { return !there.empires.contains(id); });
            }
        }
        return known_[s.id] = std::move(names);
    }

    std::map<std::string_view, std::vector<const Station*>> before_{};
    std::map<std::string_view, Known> known_{};
};

// The placeholders of one text key, each once with the languages that have it: those that are wrong everywhere, and
// those that name a place, an empire or the date, which depends on the station.
struct KeyNames {
    std::map<std::string, std::vector<std::string>, std::less<>> wrong{}, names{}, flags{};  // flags: as counters
};
KeyNames names_in(const Campaign& campaign, const Texts& texts, const std::string& key) {
    KeyNames out;
    for (const std::string& language : campaign.languages) {
        if (!texts.has(key, language)) {
            continue;
        }
        each_placeholder(
            texts.find(key, language), [](std::string_view) {},
            [&](std::string_view inside) {
                const Placeholder p = split(inside);
                const bool named = p.kind == "place" || p.kind == "empire" || p.kind == "date";
                const auto variable = p.kind == "counter"
                                          ? std::ranges::find(campaign.variables, p.value, &Variable::id)
                                          : campaign.variables.end();
                const bool right = is_known(p) && (p.kind != "counter" || variable != campaign.variables.end());
                const bool flag = right && p.kind == "counter" && !variable->counter;
                if (right && !named && !flag) {
                    return;
                }
                auto& list = flag ? out.flags : right ? out.names : out.wrong;
                const auto at = list.find(inside);
                auto& languages = at == list.end() ? list[std::string{inside}] : at->second;
                if (languages.empty() || languages.back() != language) {
                    languages.push_back(language);
                }
            });
    }
    return out;
}

// Tells the signs of a text that the player will not see as they are written; what stands in a placeholder is none.
template <class Tell>
void letters_of(const Texts& texts, const TextUse& use, const std::string& language, const std::string& file,
                Tell&& tell) {
    std::string missing, turned;
    each_placeholder(
        texts.find(use.key, language), [&](std::string_view plain) { add_unshown_signs(plain, missing, turned); },
        [](std::string_view) {});
    for (const auto& [fault, signs] :
         {std::pair{Fault::letters_not_shown, missing}, std::pair{Fault::signs_of_german_letters, turned}}) {
        if (!signs.empty()) {
            tell(numbered(fault, {use.key, signs}, file, texts.line(use.key, language), use.station, true));
        }
    }
}

// The letters a text has in the fonts of the game: an ellipsis is three dots there.
std::size_t shown_length(std::string_view text) {
    std::size_t out = 0;
    while (!text.empty()) {
        const std::size_t length = utf8_sign(text);
        const auto shown = font_sign(code_point(text, length));
        out += shown ? shown->size() : std::size_t{1};
        text.remove_prefix(length);
    }
    return out;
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
    if (p.kind == "date") {
        return c.now < 0 ? std::nullopt : std::optional{stardate_text(0, c.date_separator, c.now)};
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
    const auto problem = [&](std::uint32_t line, std::string en, std::string de) {
        if (room_for(problems, false)) {
            problems.push_back(
                {.file = std::string{file}, .line = line, .text = std::move(en), .text_de = std::move(de)});
        }
    };
    const auto told = [&](std::uint32_t line, Fault fault, std::vector<std::string> values) {
        if (room_for(problems, false)) {
            problems.push_back(numbered(fault, std::move(values), std::string{file}, line));
        }
    };
    if (!is_language(language)) {
        problem(0, "the name of the file must be a language like en.json or pt-BR.json",
                "die Datei muss nach einer Sprache heißen, wie de.json oder pt-BR.json");
        return;
    }
    if (json.size() > kMaxTextFile) {
        told(0, Fault::file_too_large, {std::to_string(json.size()), std::to_string(kMaxTextFile)});
        return;
    }
    const JsonParseResult parsed = parse_json(json);
    if (!parsed.value) {
        JsonWords words = json_words(parsed);
        problem(words.line, std::move(words.en), std::move(words.de));
        return;
    }
    if (!parsed.value->is_object()) {
        problem(parsed.value->line, "the file must be one list in brackets: { \"name\": \"text\", ... }",
                "die Datei muss eine einzige Liste in Klammern sein: { \"name\": \"Text\", ... }");
        return;
    }
    if (parsed.value->members.size() > kMaxTexts) {
        problem(0, std::format("{} texts, at most {} are allowed", parsed.value->members.size(), kMaxTexts),
                std::format("{} Texte, erlaubt sind höchstens {}", parsed.value->members.size(), kMaxTexts));
        return;
    }
    List list;
    std::map<std::string, std::uint32_t, std::less<>> lines;
    for (const JsonMember& m : parsed.value->members) {
        if (!is_text_key(m.key)) {
            const std::string key = log::untrusted(m.key, 60);
            problem(m.value.line, std::format("the name \"{}\" must have small letters, digits, _ and dots only", key),
                    std::format("der Name \"{}\" darf nur kleine Buchstaben, Ziffern, _ und Punkte haben, keinen "
                                "Umlaut",
                                key));
        } else if (!m.value.is_string()) {
            problem(m.value.line, std::format("behind {} must stand a text between quotation marks", m.key),
                    std::format("hinter {} muss ein Text zwischen Anführungszeichen stehen", m.key));
        } else if (utf8_length(m.value.string) > kMaxTextLength) {
            told(m.value.line, Fault::text_too_long, {m.key, std::to_string(kMaxTextLength)});
        } else if (std::ranges::any_of(m.value.string, [](char c) {
                       return (static_cast<unsigned char>(c) < 0x20U && c != '\n') || c == 0x7F;
                   })) {
            problem(m.value.line,
                    std::format("{} contains a control character; only the line break \\n is allowed", m.key),
                    std::format("{} enthält ein Steuerzeichen; erlaubt ist nur \\n für eine neue Zeile", m.key));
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

bool Texts::has_language(std::string_view language) const {
    return languages_.contains(language);
}

std::vector<std::string_view> Texts::keys(std::string_view language) const {
    std::vector<std::string_view> out;
    if (const auto list = languages_.find(language); list != languages_.end()) {
        for (const auto& [key, text] : list->second) {
            out.push_back(key);
        }
    }
    return out;
}

bool Texts::has(std::string_view key, std::string_view language) const {
    const auto list = languages_.find(language);
    return list != languages_.end() && list->second.contains(key);
}

std::string Texts::with_light(std::string_view key, std::string_view language) const {
    std::string light = std::string{key} + std::string{kLightText};
    return has(light, has(key, language) ? language : std::string_view{default_}) ? light : std::string{key};
}

std::uint32_t Texts::line(std::string_view key, std::string_view language) const {
    const auto list = lines_.find(language);
    if (list == lines_.end()) {
        return 0;
    }
    const auto at = list->second.find(key);
    return at == list->second.end() ? 0 : at->second;
}

std::string star_name_fault(std::string_view name, bool strict) {
    // Letters of a language stand on these in its fonts (render::font_letters).
    constexpr std::string_view kGermanSigns = "][{}$#|", kOtherSigns = "&<=>`";
    constexpr std::array<std::string_view, 7> kUmlauts{"\u00C4", "\u00D6", "\u00DC", "\u00E4",
                                                       "\u00F6", "\u00FC", "\u00DF"};
    if (name.empty() || name.front() == ' ' || name.back() == ' ') {
        return "is empty or has a blank at an end";
    }
    std::size_t letters = 0;
    for (std::size_t i = 0; i < name.size(); ++letters) {
        const char c = name[i];
        if (c >= 0x20 && c < 0x7F) {
            if (kGermanSigns.find(c) != std::string_view::npos ||
                (strict && kOtherSigns.find(c) != std::string_view::npos)) {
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

void check_texts(const Campaign& campaign, const Texts& texts, std::vector<Problem>& problems, FilesFrom from,
                 const std::vector<TextUse>& script) {
    const auto problem = [&](Problem p) {
        if (room_for(problems, p.warning)) {
            problems.push_back(std::move(p));
        }
    };
    // The names of places go into the stars of the map. A name that stands at many places is measured once.
    std::set<std::string_view> names;
    for (const Station& s : campaign.stations) {
        for (const Place& p : s.map.places) {
            if (!names.insert(p.name).second) {
                continue;
            }
            for (const std::string& language : campaign.languages) {
                if (p.name.empty() || !texts.has(p.name, language)) {
                    continue;  // missing texts are told below
                }
                const std::string name = texts.find(p.name, language);
                if (const std::string fault = star_name_fault(name); !fault.empty()) {
                    OPENMOO2_LOG_DEBUG("campaign", "the name of the place {} {}", p.id, fault);
                    // From a save: cut to the field, other signs only look wrong. The signs of the languages beside
                    // English and German were allowed before #1592, and older campaigns still open.
                    problem(numbered(Fault::star_name, {name, p.id, std::to_string(kStarNameLetters)},
                                     std::format("text/{}.json", language), texts.line(p.name, language), s.id,
                                     from == FilesFrom::save || star_name_fault(name, false).empty()));
                }
            }
        }
    }
    // The names of ships and rulers are cut to what their fields hold.
    std::set<std::pair<std::string_view, std::size_t>> measured;
    const auto long_name = [&](const std::string& key, std::size_t longest, std::string_view station) {
        if (!measured.insert({key, longest}).second) {
            return;
        }
        for (const std::string& language : campaign.languages) {
            const std::size_t letters = texts.has(key, language) ? shown_length(texts.find(key, language)) : 0;
            if (letters > longest) {
                problem(numbered(Fault::name_cut, {key, std::to_string(letters), std::to_string(longest)},
                                 std::format("text/{}.json", language), texts.line(key, language), std::string{station},
                                 true));
            }
        }
    };
    for (const std::string& language : campaign.languages) {
        const std::size_t letters =
            texts.has(campaign.summary, language) ? utf8_length(texts.find(campaign.summary, language)) : 0;
        if (letters > kSummaryLetters) {
            problem(numbered(Fault::summary_long,
                             {campaign.summary, std::to_string(letters), std::to_string(kSummaryLetters)},
                             std::format("text/{}.json", language), texts.line(campaign.summary, language), {}, true));
        }
    }
    // Titles and goals are headings and lines of their own: an empty one is a row without a name, a long title is cut.
    std::set<std::string_view> short_ones;
    const auto short_text = [&](const std::string& key, std::string_view station, bool title) {
        short_ones.insert(key);
        for (const std::string& language : campaign.languages) {
            if (key.empty() || !texts.has(key, language)) {
                continue;
            }
            const std::string text = texts.find(key, language);
            const std::string file = std::format("text/{}.json", language);
            const std::uint32_t line = texts.line(key, language);
            if (text.find_first_not_of(" \n") == std::string::npos) {
                problem(numbered(Fault::text_empty, {key}, file, line, std::string{station}, true));
            } else if (title && (utf8_length(text) > kTitleSigns || text.find('\n') != std::string::npos)) {
                problem(numbered(Fault::title_long, {key, std::to_string(kTitleSigns)}, file, line,
                                 std::string{station}, true));
            }
        }
    };
    short_text(campaign.title, {}, true);
    for (const Variable& v : campaign.variables) {
        short_text(v.show, {}, false);
    }
    for (const Station& s : campaign.stations) {
        short_text(s.title, s.id, true);
        for (const auto& goal : s.map.goals) {
            short_text(goal.text, s.id, false);
        }
    }
    long_name(campaign.ruler, kRulerLetters, {});
    for (const Station& s : campaign.stations) {
        for (const Empire& e : s.map.empires) {
            long_name(e.ruler, kRulerLetters, s.id);
        }
        for (const Design& d : s.map.designs) {
            long_name(d.name, static_cast<std::size_t>(sim::kDesignNameMax), s.id);
        }
    }
    // Of a language without a file, or whose file has a mistake of its own, no single text is told as missing: that
    // would be one slip in fifty sentences.
    std::set<std::string_view> without_texts;
    for (const std::string& language : campaign.languages) {
        const std::string file = std::format("text/{}.json", language);
        if (texts.has_language(language)) {
            continue;
        }
        without_texts.insert(language);
        if (std::ranges::none_of(problems, [&](const Problem& p) { return !p.warning && p.file == file; })) {
            problem(numbered(Fault::language_missing, {language, file}, file, 0, {},
                             language != campaign.default_language));
        }
    }
    std::vector<TextUse> used = used_texts(campaign);
    std::set<std::string, std::less<>> by_script;  // shown by the script alone
    for (const TextUse& use : script) {
        if (std::ranges::none_of(used, [&](const TextUse& u) { return u.key == use.key; })) {
            used.push_back(use);
            by_script.insert(use.key);
        }
    }
    // The second texts of the guides (#2501): each may be missing, but one that is there is checked as every other.
    std::set<std::string, std::less<>> second;
    for (const Station& s : campaign.stations) {
        const auto look = [&](const std::string& key) {
            const std::string light = key + std::string{kLightText};
            const bool there = std::ranges::any_of(
                campaign.languages, [&](const std::string& language) { return texts.has(light, language); });
            if (!key.empty() && there && std::ranges::none_of(used, [&](const TextUse& u) { return u.key == light; })) {
                used.push_back({.key = light, .line = 0, .station = s.id});
                second.insert(light);
            }
        };
        for (const GuideStep& step : s.map.guide.steps) {
            std::ranges::for_each(step.pages, look);
            for (const GuidePlace& place : step.way) {
                look(place.text);
            }
        }
    }
    // A text nothing uses whose name is nearly the one that is missing; looked for a few times only, each takes a
    // while.
    std::map<std::string_view, std::vector<std::string_view>> idle;
    std::size_t looked = 0;
    const auto misspelt = [&](const std::string& key, const std::string& language) {
        constexpr std::size_t kMostLooked = 50;
        if (++looked > kMostLooked) {
            return std::string_view{};
        }
        const auto [names_of, fresh] = idle.try_emplace(language);
        if (fresh) {
            std::set<std::string_view> in_use;
            for (const TextUse& use : used) {
                in_use.insert(use.key);
            }
            names_of->second = texts.keys(language);
            std::erase_if(names_of->second, [&](std::string_view name) { return in_use.contains(name); });
        }
        return nearest(key, names_of->second);
    };
    for (const TextUse& use : used) {
        for (const std::string& language : campaign.languages) {
            const std::string file = std::format("text/{}.json", language);
            if (texts.has(use.key, language)) {
                const std::string words = texts.find(use.key, language);
                // The pages, questions and answers; titles and goals were looked at above, the script knows its own.
                if (words.find_first_not_of(" \n") == std::string::npos && !short_ones.contains(use.key) &&
                    !names.contains(use.key) && !by_script.contains(use.key) && use.key != campaign.summary) {
                    problem(
                        numbered(Fault::text_empty, {use.key}, file, texts.line(use.key, language), use.station, true));
                }
                if (!names.contains(use.key)) {  // those of places were looked at above
                    letters_of(texts, use, language, file, problem);
                }
            } else if (!without_texts.contains(language) && !second.contains(use.key)) {
                // A campaign that opened before this check still opens.
                const bool needed = language == campaign.default_language && !by_script.contains(use.key);
                if (const std::string_view near = misspelt(use.key, language); !near.empty()) {
                    problem(numbered(Fault::text_misspelt, {use.key, language, std::string{near}}, file,
                                     texts.line(near, language), use.station, !needed));
                    continue;
                }
                // Missing in the main language nothing is shown; only the script's own stays a warning.
                problem(
                    numbered(language == campaign.default_language ? Fault::text_missing : Fault::translation_missing,
                             {use.key, language}, file, 0, use.station, !needed));
            }
        }
    }
    // The placeholders. Every text is read once, however many stations show it.
    const auto tell = [&](const std::string& key, const std::string& station, const std::string& name,
                          const std::vector<std::string>& languages) {
        for (const std::string& language : languages) {
            problem(numbered(Fault::unknown_placeholder, {key, name}, std::format("text/{}.json", language),
                             texts.line(key, language), station, true));
        }
    };
    std::map<std::string, KeyNames> read;
    for (const TextUse& use : used) {
        if (!room_for(problems, true)) {
            return;
        }
        const KeyNames& found = read[use.key] = names_in(campaign, texts, use.key);
        for (const auto& [name, languages] : found.wrong) {
            tell(use.key, use.station, name, languages);
        }
        for (const auto& [name, languages] : found.flags) {
            for (const std::string& language : languages) {  // it was shown like that before, so it stays a number
                problem(
                    {.warning = true,
                     .file = std::format("text/{}.json", language),
                     .line = texts.line(use.key, language),
                     .station = use.station,
                     .text = std::format("the text \"{}\" shows {{{}}}, but that is a flag, no counter: the player "
                                         "reads 0 or 1",
                                         use.key, name),
                     .text_de = std::format("der Text \"{}\" zeigt {{{}}}, das ist aber ein Schalter (\"flag\"), kein "
                                            "Zähler: Der Spieler liest 0 oder 1",
                                            use.key, name)});
            }
        }
        for (const auto& [name, languages] : found.names) {
            if (use.station.empty() && !by_script.contains(use.key)) {  // a text of the whole campaign stands on no map
                tell(use.key, use.station, name, languages);
            }
        }
    }
    const KnownNames names_at(campaign);
    const std::map<std::string_view, Known>& known = names_at.all();
    const Known nothing{};
    // The script shows its texts on any map: what no map has is a slip. What any station knows is put together once: a
    // text can hold thousands of names, and each would cost a look at every station.
    Known anywhere;
    for (const Known& there : known | std::views::values) {
        anywhere.date = anywhere.date || there.date;
        anywhere.places.insert(there.places.begin(), there.places.end());
        anywhere.empires.insert(there.empires.begin(), there.empires.end());
    }
    for (const std::string& key : by_script) {
        for (const auto& [name, languages] : read[key].names) {
            if (!room_for(problems, true)) {
                return;  // nothing more is told
            }
            if (!anywhere.has(split(name))) {
                tell(key, {}, name, languages);
            }
        }
    }
    // What a scene names is gathered once, for many maps may show the same long scenes; only where a map lacks one of
    // the names its texts are looked through.
    struct OfScene {
        std::vector<std::string> keys{};  // the texts that name something
        std::set<std::string, std::less<>> names{};
    };
    // No station knows more names than its places, its empires and the date, written "date" or "date:". A scene that
    // has more lacks one everywhere, so the rest need not be gathered: many scenes can share long texts full of names.
    constexpr std::size_t kMostKnown = kMaxPlaces + kMaxEmpires + 2;
    std::vector<OfScene> scenes;
    for (const Scene& scene : campaign.scenes) {
        OfScene& of = scenes.emplace_back();
        for (const TextUse& use : scene_texts(scene)) {
            const auto& names_here = read[use.key].names;
            if (!names_here.empty()) {
                of.keys.push_back(use.key);
                for (const std::string& name : names_here | std::views::keys) {
                    if (of.names.size() > kMostKnown) {
                        break;
                    }
                    ++gathered;
                    of.names.insert(name);
                }
            }
        }
    }
    for (const Station& s : campaign.stations) {
        const auto at = known.find(s.id);
        const Known& here = at == known.end() ? nothing : at->second;
        std::set<std::string, std::less<>> told;  // a text is told once for a station
        const auto look = [&](const std::string& key) {
            if (!told.insert(key).second) {
                return;
            }
            for (const auto& [name, languages] : read[key].names) {
                if (!here.has(split(name))) {
                    tell(key, s.id, name, languages);
                }
            }
        };
        for (const TextUse& use : station_texts(s)) {
            look(use.key);
            if (const std::string light = use.key + std::string{kLightText}; second.contains(light)) {
                look(light);
            }
        }
        for (const std::size_t scene : scenes_of(campaign, s)) {
            if (std::ranges::all_of(scenes[scene].names, [&](const auto& name) { return here.has(split(name)); })) {
                continue;
            }
            for (const std::string& key : scenes[scene].keys) {
                look(key);
                if (!room_for(problems, true)) {
                    return;
                }
            }
        }
        if (!room_for(problems, true)) {
            return;
        }
    }
}

std::size_t scene_names_gathered() noexcept {
    return gathered;
}
std::size_t names_looked_up() noexcept {
    return looked_up;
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
