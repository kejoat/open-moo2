// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The forms of what a campaign leaves open at its start (start_reader.hpp).
#include "start_reader.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/sim/custom_race.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::campaign {
namespace {

constexpr int kLastRace = 12, kLastBanner = 7;
constexpr int kLastPick = static_cast<int>(sim::kPickBytes) - 1, kLastGroup = 9, kHomePick = 15;

// The values an option can have, and where a free one begins (as a new game does).
struct Range {
    int low = 0, high = 0, begins = 0;
};
// `taken`: what the player can have taken. More than eight empires have a banner each, so "ask" goes on to the last
// one there is; an author names only the eight that every map has.
Range range_of(StartOption option, bool taken = false) noexcept {
    switch (option) {
        case StartOption::race:
            return {0, kLastRace, 0};
        case StartOption::banner:
            return {0, taken ? int{sim::kMostPlayers} - 1 : kLastBanner, 0};
        case StartOption::game_level:
            return {0, sim::kDifficultyCount - 1, 2};
        case StartOption::size:
            return {0, sim::kGalaxySizeCount - 1, 1};
        case StartOption::age:
            return {0, sim::kGalaxyAgeCount - 1, 1};
        case StartOption::players:
            return {sim::kMinPlayers, sim::kMostPlayers, 5};
        case StartOption::tech_level:
            return {0, sim::kTechLevelCount - 1, 1};
        case StartOption::tactical_combat:
        case StartOption::random_events:
        case StartOption::invaders:
            break;
    }
    return {0, 1, 1};
}
bool is_switch(StartOption option) noexcept {
    return option >= StartOption::tactical_combat;
}

// What a value may be, for the sentences.
std::string wanted(StartOption option, bool german, bool taken) {
    const Range r = range_of(option, taken);
    if (is_switch(option)) {
        return german ? "true oder false" : "true or false";
    }
    std::string out = std::format("{} {} {}", r.low, german ? "bis" : "to", r.high);
    if (option == StartOption::race) {
        out += german ? " oder \"own\"" : " or \"own\"";
    }
    return out;
}

template <class T>
void add_once(std::vector<T>& list, const T& value) {
    if (std::ranges::find(list, value) == list.end()) {
        list.push_back(value);
    }
}

}  // namespace

int StartReader::whole(const JsonValue& v, std::string_view name, int low, int high) const {
    if (!v.is_integer() || v.integer < low || v.integer > high) {
        tell_(v.line, std::format("\"{}\" is {} to {}, not {}", name, low, high, json_excerpt(v)),
              std::format("\"{}\" ist {} bis {}, nicht {}", name, low, high, json_excerpt(v)));
        return low;
    }
    return static_cast<int>(v.integer);
}

std::span<const JsonValue> StartReader::list(const JsonValue& v, std::string_view name, std::size_t least,
                                             std::size_t most) const {
    if (!v.is_array()) {
        tell_(v.line, std::format("\"{}\" must be a list [ ], not {}", name, json_excerpt(v)),
              std::format("\"{}\" muss eine Liste [ ] sein, nicht {}", name, json_excerpt(v)));
        return {};
    }
    if (v.items.size() < least || v.items.size() > most) {
        tell_(v.line, std::format("\"{}\" has {} entries; {} to {} are allowed", name, v.items.size(), least, most),
              std::format("\"{}\" hat {} Einträge; erlaubt sind {} bis {}", name, v.items.size(), least, most));
        return {};
    }
    return v.items;
}

// ---- the forms of an option ----

std::optional<int> StartReader::value(const JsonValue& v, StartOption option, bool taken) const {
    if (is_switch(option) && v.is_bool()) {
        return v.boolean ? 1 : 0;
    }
    if (option == StartOption::race && v.is_string() && v.string == "own") {
        return kOwnRace;
    }
    const Range r = range_of(option, taken);
    if (!is_switch(option) && v.is_integer() && v.integer >= r.low && v.integer <= r.high) {
        return static_cast<int>(v.integer);
    }
    tell_(v.line, std::format("\"{}\" is {}, not {}", to_string(option), wanted(option, false, taken), json_excerpt(v)),
          std::format("\"{}\" ist {}, nicht {}", to_string(option), wanted(option, true, taken), json_excerpt(v)));
    return std::nullopt;
}

// { "from": 3, "to": 6, "begins_with": 4 }, for the number of empires also "drawn".
void StartReader::range(const JsonValue& v, StartOption option, Open& out) const {
    const std::string_view name = to_string(option);
    const bool players = option == StartOption::players;
    if (!players && option != StartOption::size && option != StartOption::age && option != StartOption::tech_level) {
        tell_(v.line, std::format("\"{}\" takes no \"from\" and \"to\": write a list", name),
              std::format("\"{}\" kennt kein \"from\" und \"to\": Schreibe eine Liste", name));
        return;
    }
    const std::string quoted = std::format("\"{}\"", name);
    if (players) {
        only_(v, {quoted, quoted}, {"from", "to", "begins_with", "drawn"});
    } else {
        only_(v, {quoted, quoted}, {"from", "to", "begins_with"});
    }
    const JsonValue* const from = v.find("from");
    const JsonValue* const to = v.find("to");
    if (from == nullptr || to == nullptr) {
        tell_(v.line, std::format("\"{}\" needs \"from\" and \"to\"", name),
              std::format("\"{}\" braucht \"from\" und \"to\"", name));
        return;
    }
    const auto low = value(*from, option), high = value(*to, option);
    if (!low || !high) {
        return;
    }
    if (*low >= *high) {
        tell_(v.line, std::format("\"{}\" goes from {} to {}: \"from\" must be the smaller one", name, *low, *high),
              std::format("\"{}\" geht von {} bis {}: \"from\" muss die kleinere Zahl sein", name, *low, *high));
        return;
    }
    for (int n = *low; n <= *high; ++n) {
        out.values.push_back(n);
    }
    out.begins = *low;
    if (const JsonValue* begins = v.find("begins_with")) {
        const auto first = value(*begins, option);
        if (first && !out.allows(*first)) {
            tell_(begins->line,
                  std::format("\"{}\" cannot begin with {}: it goes from {} to {}", name, *first, *low, *high),
                  std::format("\"{}\" kann nicht mit {} beginnen: Es geht von {} bis {}", name, *first, *low, *high));
        }
        out.begins = first.value_or(out.begins);
    }
    if (const JsonValue* drawn = v.find("drawn"); drawn != nullptr && players) {
        if (!drawn->is_bool()) {
            tell_(drawn->line, std::format("\"drawn\" is true or false, not {}", json_excerpt(*drawn)),
                  std::format("\"drawn\" ist true oder false, nicht {}", json_excerpt(*drawn)));
        }
        out.drawn = drawn->boolean;
    }
    if (players && !out.drawn) {
        out.values.push_back(kByLot);
    }
    out.begins = out.drawn ? kByLot : out.begins;
}

void StartReader::option(const JsonValue& v, StartOption option, Open& out) const {
    out = Open{.line = v.line};
    const std::string_view name = to_string(option);
    if (v.is_string() && v.string == "ask") {
        const Range r = range_of(option, true);
        for (int n = r.low; n <= r.high; ++n) {
            out.values.push_back(n);
        }
        if (option == StartOption::race) {
            out.values.push_back(kOwnRace);
        } else if (option == StartOption::players) {
            out.values.push_back(kByLot);
        }
        out.begins = r.begins;
        return;
    }
    if (v.is_object()) {
        range(v, option, out);
        return;
    }
    if (!v.is_array()) {
        if (const auto one = value(v, option)) {
            out.values = {*one};
            out.begins = *one;
        }
        return;
    }
    if (v.items.size() == 1) {
        tell_(v.line, std::format("\"{}\" has one value in a list: write the value without brackets", name),
              std::format("\"{}\" hat nur einen Wert in einer Liste: Schreibe ihn ohne Klammern", name));
        return;
    }
    for (const JsonValue& item : list(v, name, 2, kMaxChoiceValues)) {
        const auto one = value(item, option);
        if (one && out.allows(*one)) {
            tell_(item.line, std::format("\"{}\" has the value {} twice", name, json_excerpt(item)),
                  std::format("\"{}\" hat den Wert {} zweimal", name, json_excerpt(item)));
        } else if (one) {
            out.values.push_back(*one);
        }
    }
    out.begins = out.values.empty() ? 0 : out.values.front();
}

// ---- the own race ----

void StartReader::own_race(const JsonValue& v, OwnRace& out) const {
    out.line = v.line;
    only_(v, {"\"own_race\"", "\"own_race\""}, {"picks", "give_back", "closed", "pictures"});
    if (const JsonValue* m = v.find("picks")) {
        out.picks = whole(*m, "picks", 0, kMostPicks);
    }
    if (const JsonValue* m = v.find("give_back")) {
        out.give_back = whole(*m, "give_back", 0, kMostPicks);
    }
    if (const JsonValue* m = v.find("pictures")) {
        out.pictures.clear();
        for (const JsonValue& item : list(*m, "pictures", 1, sim::kRaceCount)) {
            add_once(out.pictures, whole(item, "pictures", 0, kLastRace));
        }
        std::ranges::sort(out.pictures);
    }
    const JsonValue* const closed = v.find("closed");
    if (closed == nullptr) {
        return;
    }
    for (const JsonValue& c : list(*closed, "closed", 0, sim::kPickBytes)) {
        const JsonValue* const number = c.is_object() ? c.find("pick") : nullptr;
        if (number == nullptr) {
            tell_(c.line,
                  std::format("an entry of \"closed\" is like {{ \"pick\": 3, \"options\": [3] }}, not {}",
                              json_excerpt(c)),
                  std::format("ein Eintrag von \"closed\" ist wie {{ \"pick\": 3, \"options\": [3] }}, nicht {}",
                              json_excerpt(c)));
            continue;
        }
        only_(c, {"an entry of \"closed\"", "ein Eintrag von \"closed\""}, {"pick", "options"});
        const int pick = whole(*number, "pick", 0, kLastPick);
        const JsonValue* const options = c.find("options");
        if (options == nullptr) {
            out.closed.push_back({.pick = pick, .option = kWholePick});
            continue;
        }
        Condition read;
        read.number = pick;
        pick_options(*options, read);
        for (const int option : read.values) {
            out.closed.push_back({.pick = pick, .option = option});
        }
    }
}

// The options of a pick: the government 0 to 3, a group 1 to 3, the home 1 (rich) and -1 (poor); others have none.
void StartReader::pick_options(const JsonValue& v, Condition& out) const {
    const int pick = out.number;
    const bool home = pick == kHomePick;
    if (pick > kLastGroup && !home) {
        tell_(v.line, std::format("the pick {} has no \"options\": a race has it or not", pick),
              std::format("die Eigenschaft {} hat keine \"options\": Ein Volk hat sie oder nicht", pick));
        return;
    }
    constexpr std::size_t kMostOptions = 4;
    for (const JsonValue& item : list(v, "options", 1, kMostOptions)) {
        const int option = whole(item, "options", home ? -1 : pick == 0 ? 0 : 1, home ? 1 : 3);
        if (home && option == 0) {
            tell_(item.line, "the options of the pick 15 are 1 (rich home) and -1 (poor home)",
                  "die Eigenschaft 15 kennt die \"options\" 1 (reiche Heimat) und -1 (arme Heimat)");
        } else {
            add_once(out.values, option);
        }
    }
}

// ---- difficulty and rules ----

void StartReader::levels(const JsonValue& v, std::array<bool, kLevels>& out) const {
    out = {};
    for (const JsonValue& item : list(v, "levels", 1, kLevels)) {
        const auto level = item.is_string() ? parse_level(item.string) : std::nullopt;
        if (!level) {
            tell_(item.line, std::format("\"levels\" has easy, normal and hard, not {}", json_excerpt(item)),
                  std::format("\"levels\" kennt easy, normal und hard, nicht {}", json_excerpt(item)));
        } else {
            if (out[static_cast<std::size_t>(*level)] && !saved_) {
                tell_(item.line, std::format("\"levels\" has the value {} twice", json_excerpt(item)),
                      std::format("\"levels\" hat den Wert {} zweimal", json_excerpt(item)));
            }
            out[static_cast<std::size_t>(*level)] = true;
        }
    }
}

void StartReader::rules(const JsonValue& v, StartRules& out) const {
    out.rules_line = v.line;
    if (v.is_string() && v.string == "ask") {
        out.open_rules_all = true;
        return;
    }
    const auto registry = sim::rule_option_registry();
    for (const JsonValue& item : list(v, "open", 1, kMaxOpenRules)) {
        const std::string id = item.is_string() ? item.string : std::string{};
        if (sim::classic_only(id)) {
            continue;
        }
        const sim::RuleOptionDef* const def = sim::find_rule_option(registry, id);
        const std::string name = json_excerpt(item);
        if (saved_) {
            // What a later program offers in another way closes no game that was begun with it (#1410).
            if (def != nullptr) {
                add_once(out.open_rules, id);
            }
        } else if (def == nullptr || !sim::selectable_in(*def, sim::RuleMode::remake)) {
            tell_(item.line, std::format("\"open\": there is no rule option {} to choose", name),
                  std::format("\"open\": Eine Regel {} steht nicht zur Auswahl", name));
        } else if (!sim::has_rule_line(*def) && sim::galaxy_setting_of(id) == nullptr) {
            // A step of a setting of the galaxy opens the whole setting.
            // Nobody could reach it: it is a further way of a rule and stands in the window by the first one.
            tell_(item.line,
                  std::format("\"open\": the rule option {} has no line of its own in the rules window", name),
                  std::format("\"open\": Die Regel {} hat keine eigene Zeile im Fenster der Regeln", name));
        } else {
            add_once(out.open_rules, id);
        }
    }
}

// ---- the conditions ----

void StartReader::chosen(const JsonValue& v, Condition& out) const {
    out.asks = Asks::chosen;
    only_(v, {"the condition \"chosen\"", "die Bedingung \"chosen\""}, {"is", "option", "one_of"});
    const JsonValue* const name = v.find("option");
    const auto option = name != nullptr && name->is_string() ? parse_start_option(name->string) : std::nullopt;
    const JsonValue* const values = v.find("one_of");
    if (!option || values == nullptr) {
        tell_(v.line,
              "the condition \"chosen\" needs \"option\" (race, banner, game_level, size, age, players, tech_level, "
              "tactical_combat, random_events or invaders) and \"one_of\"",
              "die Bedingung \"chosen\" braucht \"option\" (race, banner, game_level, size, age, players, tech_level, "
              "tactical_combat, random_events oder invaders) und \"one_of\"");
        return;
    }
    out.number = static_cast<int>(*option);
    for (const JsonValue& item : list(*values, "one_of", 1, kMaxChoiceValues)) {
        if (const auto one = value(item, *option, true)) {
            add_once(out.values, *one);
        }
    }
}

void StartReader::race_pick(const JsonValue& v, Condition& out) const {
    out.asks = Asks::race_pick;
    only_(v, {"the condition \"race_pick\"", "die Bedingung \"race_pick\""}, {"is", "pick", "options"});
    const JsonValue* const pick = v.find("pick");
    if (pick == nullptr) {
        tell_(v.line, "the condition \"race_pick\" needs \"pick\"", "die Bedingung \"race_pick\" braucht \"pick\"");
        return;
    }
    out.number = whole(*pick, "pick", 0, kLastPick);
    if (const JsonValue* options = v.find("options")) {
        pick_options(*options, out);
    } else if (out.number == 0) {
        tell_(v.line, "every race has a government: the condition \"race_pick\" needs \"options\" for the pick 0",
              "jedes Volk hat eine Regierung: Die Bedingung \"race_pick\" braucht für die Eigenschaft 0 \"options\"");
    }
}

}  // namespace openmoo2::campaign
