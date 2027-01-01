// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The strict reader of campaign.json: JSON to the model, then the checks that need the whole file (checks.cpp).
#include <algorithm>
#include <charconv>
#include <format>
#include <initializer_list>
#include <set>
#include <span>
#include <utility>

#include "checks.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/json_words.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "start_reader.hpp"

namespace openmoo2::campaign {
namespace {

using sim::CampaignOrderKind;
using sim::ConditionKind;

template <class T>
using Names = std::initializer_list<std::pair<std::string_view, T>>;

// Which fields a condition takes; `*_optional` may be left out.
struct ConditionForm {
    std::string_view name;
    ConditionKind kind;
    bool who = false, whom = false, place = false, place_optional = false;
    std::string_view amount{};  // the field of the number that is compared
    bool amount_optional = false;
    bool number = false, hull = false, treaty = false, state = false;
    std::string_view ref{};  // "variable", "goal" or "group"
    bool whom_optional = false;
    bool of_start = false;  // "of_start" may stand in the place of the amount
    bool since = false;     // "since": "start"
};
constexpr std::array kConditions{
    ConditionForm{.name = "turn_reached", .kind = ConditionKind::turn_reached, .amount = "turn"},
    ConditionForm{.name = "owns_star", .kind = ConditionKind::owns_star, .who = true, .place = true},
    ConditionForm{
        .name = "owns_systems", .kind = ConditionKind::owns_systems, .who = true, .amount = "count", .of_start = true},
    ConditionForm{.name = "colonies",
                  .kind = ConditionKind::colonies,
                  .who = true,
                  .place_optional = true,
                  .amount = "count",
                  .of_start = true},
    ConditionForm{.name = "population",
                  .kind = ConditionKind::population,
                  .who = true,
                  .place_optional = true,
                  .amount = "at_least",
                  .of_start = true},
    ConditionForm{.name = "building",
                  .kind = ConditionKind::building,
                  .who = true,
                  .place_optional = true,
                  .amount = "count",
                  .amount_optional = true,
                  .number = true},
    ConditionForm{.name = "treasury", .kind = ConditionKind::treasury, .who = true, .amount = "at_least"},
    ConditionForm{.name = "income", .kind = ConditionKind::income, .who = true, .amount = "at_least"},
    ConditionForm{.name = "technology", .kind = ConditionKind::technology, .who = true, .number = true},
    ConditionForm{.name = "ships_at",
                  .kind = ConditionKind::ships_at,
                  .who = true,
                  .place = true,
                  .amount = "count",
                  .amount_optional = true,
                  .hull = true},
    ConditionForm{.name = "leader", .kind = ConditionKind::leader, .who = true, .number = true},
    ConditionForm{.name = "contact", .kind = ConditionKind::contact, .who = true, .whom = true},
    ConditionForm{.name = "treaty", .kind = ConditionKind::treaty, .who = true, .whom = true, .treaty = true},
    ConditionForm{.name = "war", .kind = ConditionKind::war, .who = true, .whom = true},
    ConditionForm{.name = "eliminated", .kind = ConditionKind::eliminated, .who = true},
    ConditionForm{.name = "explored", .kind = ConditionKind::explored, .who = true, .place = true},
    ConditionForm{.name = "won_council", .kind = ConditionKind::won_council, .who = true},
    ConditionForm{.name = "beat_guardian", .kind = ConditionKind::beat_guardian, .who = true},
    ConditionForm{.name = "beat_invaders", .kind = ConditionKind::beat_invaders, .who = true},
    ConditionForm{.name = "flag", .kind = ConditionKind::flag, .ref = "variable"},
    ConditionForm{.name = "counter", .kind = ConditionKind::counter, .amount = "at_least", .ref = "variable"},
    ConditionForm{.name = "goal", .kind = ConditionKind::goal, .state = true, .ref = "goal"},
    ConditionForm{.name = "difficulty", .kind = ConditionKind::difficulty},
    ConditionForm{.name = "group_alive",
                  .kind = ConditionKind::group_alive,
                  .amount = "count",
                  .amount_optional = true,
                  .ref = "group"},
    ConditionForm{.name = "group_lost", .kind = ConditionKind::group_lost, .ref = "group"},
    ConditionForm{.name = "group_at",
                  .kind = ConditionKind::group_at,
                  .place = true,
                  .amount = "count",
                  .amount_optional = true,
                  .ref = "group"},
    ConditionForm{.name = "battle_won",
                  .kind = ConditionKind::battle_won,
                  .who = true,
                  .place_optional = true,
                  .amount = "count",
                  .amount_optional = true,
                  .whom_optional = true},
    ConditionForm{.name = "battle_lost",
                  .kind = ConditionKind::battle_lost,
                  .who = true,
                  .place_optional = true,
                  .amount = "count",
                  .amount_optional = true,
                  .whom_optional = true},
    ConditionForm{.name = "battle_fought",
                  .kind = ConditionKind::battle_fought,
                  .who = true,
                  .place_optional = true,
                  .amount = "count",
                  .amount_optional = true,
                  .whom_optional = true},
    ConditionForm{.name = "ships_lost",
                  .kind = ConditionKind::ships_lost,
                  .who = true,
                  .amount = "count",
                  .amount_optional = true,
                  .hull = true,
                  .whom_optional = true},
    ConditionForm{.name = "ships_destroyed",
                  .kind = ConditionKind::ships_destroyed,
                  .who = true,
                  .amount = "count",
                  .amount_optional = true,
                  .hull = true,
                  .whom_optional = true},
    ConditionForm{.name = "colonies_lost",
                  .kind = ConditionKind::colonies_lost,
                  .who = true,
                  .amount = "count",
                  .amount_optional = true},
    ConditionForm{.name = "thefts",
                  .kind = ConditionKind::thefts,
                  .who = true,
                  .amount = "count",
                  .amount_optional = true,
                  .whom_optional = true},
    ConditionForm{.name = "spies_lost",
                  .kind = ConditionKind::spies_lost,
                  .who = true,
                  .amount = "count",
                  .amount_optional = true},
    ConditionForm{.name = "spies_caught",
                  .kind = ConditionKind::spies_caught,
                  .who = true,
                  .amount = "count",
                  .amount_optional = true},
    ConditionForm{.name = "hungry_turns",
                  .kind = ConditionKind::hungry_turns,
                  .who = true,
                  .amount = "count",
                  .amount_optional = true},
    ConditionForm{
        .name = "technologies", .kind = ConditionKind::technologies, .who = true, .amount = "count", .since = true},
    ConditionForm{.name = "ships",
                  .kind = ConditionKind::ships,
                  .who = true,
                  .amount = "count",
                  .amount_optional = true,
                  .hull = true},
    ConditionForm{.name = "ships_moving",
                  .kind = ConditionKind::ships_moving,
                  .who = true,
                  .amount = "count",
                  .amount_optional = true},
    ConditionForm{.name = "troops_at",
                  .kind = ConditionKind::troops_at,
                  .who = true,
                  .place_optional = true,
                  .amount = "count",
                  .amount_optional = true},
    ConditionForm{.name = "self_fed", .kind = ConditionKind::self_fed, .who = true},
    ConditionForm{.name = "guard_gone", .kind = ConditionKind::guard_gone, .place = true},
    ConditionForm{.name = "asked_for", .kind = ConditionKind::asked_for, .who = true, .whom = true},
};
// Known to the format, not to this version.
constexpr std::array<std::string_view, 2> kLaterConditions{"fleet_strength", "chance"};
constexpr std::array<std::string_view, 2> kLaterEffects{"hand_over_star", "spawn_monster"};
// The names of the effects, for the one that is misspelt.
constexpr std::array<std::string_view, 25> kEffects{
    "message",       "scene",        "show_goal",     "end_goal",        "set_flag",
    "add",           "end_map",      "give_money",    "reveal_star",     "create_ships",
    "remove_group",  "remove_ships", "order",         "give_technology", "give_building",
    "create_colony", "set_treaty",   "declare_war",   "lock_treaty",     "change_relation",
    "allow",         "forbid",       "change_planet", "give_leader",     "game_event"};
// What the sentences are about, in both languages.
constexpr What kCondition{"a condition", "eine Bedingung"};
constexpr What kFile{"the file", "die Datei"};
constexpr What kConditionGroup{"a group of conditions", "eine Gruppe von Bedingungen"};
constexpr What kNotCondition{"a \"not\" condition", "eine Bedingung mit \"not\""};
constexpr What kEffect{"an effect", "eine Wirkung"};
constexpr What kDesign{"a design", "ein Entwurf"};
constexpr What kWarship{"a warship", "ein Kriegsschiff"};
constexpr What kRaider{"a ship of a raid", "ein Schiff eines Überfalls"};
constexpr What kOwnDesign{"a design the game makes itself", "ein Entwurf, den das Spiel selbst macht,"};
constexpr What kWeapon{"a weapon", "eine Waffe"};
constexpr What kMap{"a map", "eine Karte"};
constexpr What kEmpire{"an empire", "ein Reich"};
constexpr What kPlace{"a place", "ein Ort"};
constexpr What kGuidePage{"a page of the guide", "eine Seite der Anleitung"};
constexpr What kBriefingPage{"a page of the briefing", "eine Seite der Einleitung"};
constexpr What kEpilogueText{"a text of the epilogue", "ein Text des Nachworts"};
constexpr What kGoal{"a goal", "ein Ziel"};
constexpr What kFailure{"a failure", "ein Eintrag von \"failures\""};
constexpr What kEvent{"an event", "ein Ereignis"};
constexpr What kLink{"a link", "ein Weg"};
constexpr What kGuidePlace{"a place of the guide", "eine Stelle der Anleitung"};
constexpr What kGuideStep{"a step of the guide", "ein Schritt der Anleitung"};
constexpr What kEnding{"an ending", "ein Ende"};
constexpr What kStation{"a station", "eine Station"};
constexpr What kSequence{"a sequence", "eine Folge (\"sequence\")"};
constexpr What kStep{"a step of a sequence", "ein Schritt einer Folge"};
constexpr What kScene{"a scene", "eine Szene (\"scenes\")"};
constexpr What kRoom{"a room", "ein Raum (\"room\")"};
constexpr What kTalkLine{"a line of a talk", "eine Zeile eines Gesprächs"};
constexpr What kAnswer{"an answer", "eine Antwort"};
constexpr What kAfter{"the condition \"after\"", "die Bedingung \"after\""};
constexpr What kSpeaker{"\"by\"", "\"by\""};
constexpr What kFork{"a choice", "eine Entscheidung (\"choice\")"};
constexpr What kForkOption{"an option of a choice", "eine Möglichkeit einer Entscheidung"};
constexpr What kAuthor{"an author", "ein Autor"};
constexpr What kStartWay{"a way of \"start\"", "ein Weg von \"start\""};
constexpr What kVariable{"a variable", "eine Variable"};
constexpr What kCounter{"a counter", "ein Zähler (\"counter\")"};
constexpr What kFlag{"a flag", "ein Schalter (\"flag\")"};
constexpr What kGalaxy{"\"galaxy\"", "\"galaxy\""};
constexpr What kBriefing{"\"briefing\"", "\"briefing\""};
constexpr What kGuide{"\"guide\"", "\"guide\""};
constexpr What kGame{"\"game\"", "\"game\""};
constexpr What kMedals{"\"medals\"", "\"medals\""};
constexpr What kResultLine{"a line of \"result_lines\"", "eine Zeile von \"result_lines\""};
constexpr What kCardLine{"a line of \"card_lines\"", "eine Zeile von \"card_lines\""};
constexpr What kRank{"a rank", "ein Rang (\"ranks\")"};
constexpr What kResearch{"\"research\"", "\"research\""};
constexpr What kBring{"\"bring\"", "\"bring\""};
constexpr What kBringMoney{"\"money\" in \"bring\"", "\"money\" in \"bring\""};
constexpr What kBringTechnologies{"\"technologies\" in \"bring\"", "\"technologies\" in \"bring\""};
constexpr What kBringLeaders{"\"leaders\" in \"bring\"", "\"leaders\" in \"bring\""};
constexpr What kPackage{"\"package\"", "\"package\""};
constexpr What kPlayer{"\"player\"", "\"player\""};
constexpr What kOwnRaceWords{"\"own_race\"", "\"own_race\""};
constexpr What kChoices{"\"choices\"", "\"choices\""};
constexpr What kDifficulty{"\"difficulty\"", "\"difficulty\""};
constexpr What kRules{"\"rules\"", "\"rules\""};
constexpr What kUntil{"\"until\"", "\"until\""};
// "; do you mean ...?" behind a name that is misspelt, else the names there are.
Said instead_of(std::string_view wrong, std::span<const std::string_view> names, bool list_all = true) {
    if (const std::string_view near = nearest(wrong, names); !near.empty()) {
        return {std::format("; do you mean \"{}\"?", near), std::format("; meinst du \"{}\"?", near)};
    }
    std::string all;
    for (const std::string_view name : names) {
        all += all.empty() ? std::string{name} : std::format(", {}", name);
    }
    return list_all ? Said{"; possible are " + all, "; möglich sind " + all} : Said{};
}

constexpr int kRaces = 13, kBanners = 8, kGameLevels = 5, kSizes = 4, kThree = 3, kMaxStar = 253;
constexpr int kMaxBuilding = 48, kMaxTechnology = 211, kMaxLeader = 66, kMaxHull = 5;
constexpr int kMaxOrbit = 4, kMaxPersonality = 5, kMaxPicture = 7, kMaxDrive = 6, kMaxArmour = 6, kMaxShield = 5,
              kMaxComputer = 5, kMaxWeapon = 39, kMaxStack = 99, kMaxSpecial = 38;
constexpr std::int64_t kMaxMood = 200;

bool is_digits(std::string_view s) noexcept {
    return !s.empty() && s.size() <= 6 && std::ranges::all_of(s, [](char c) { return c >= '0' && c <= '9'; });
}
// "1.0.0" as three numbers.
std::optional<std::array<int, 3>> version_numbers(std::string_view s) {
    std::array<int, 3> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const std::size_t dot = i + 1 < out.size() ? s.find('.') : s.size();
        if (dot == std::string_view::npos || !is_digits(s.substr(0, dot))) {
            return std::nullopt;
        }
        (void)std::from_chars(s.data(), s.data() + dot, out[i]);
        s.remove_prefix(std::min(dot + 1, s.size()));
    }
    return out;
}

// The reading itself. Every function goes on after a mistake, so the author sees all of them at once.
class Reader {
public:
    Reader(std::string_view file, std::vector<Problem>& problems, FilesFrom from)
        : file_(file),
          problems_(problems),
          saved_(from == FilesFrom::save),
          start_(
              [this](std::uint32_t line, std::string en, std::string de) { both(line, std::move(en), std::move(de)); },
              [this](const JsonValue& v, What what, std::initializer_list<std::string_view> known) {
                  only(v, what, known);
              },
              from == FilesFrom::save) {}

    std::optional<Campaign> read(std::string_view text) {
        const JsonParseResult parsed = parse_json(text);
        if (!parsed.value) {
            JsonWords words = json_words(parsed);
            both(words.line, std::move(words.en), std::move(words.de));
            return std::nullopt;
        }
        Campaign out;
        if (object(*parsed.value, kFile)) {
            whole_file(*parsed.value, out);
        }
        forget_misspelt();
        return out;
    }

private:
    // ---- problems ----
    // A slip in the writing of the file, with its sentence in both languages.
    void both(std::uint32_t line, std::string en, std::string de, bool warning = false) {
        if (room_for(problems_, warning)) {
            problems_.push_back({.warning = warning,
                                 .file = std::string{file_},
                                 .line = line,
                                 .station = station_,
                                 .text = std::move(en),
                                 .text_de = std::move(de)});
        }
    }
    // One that the author can cause in the editor, too: the sentence stands in fault_words.cpp.
    void problem(std::uint32_t line, Fault fault, std::vector<std::string> values, bool warning = false) {
        if (room_for(problems_, warning)) {
            problems_.push_back(numbered(fault, std::move(values), std::string{file_}, line, station_, warning));
        }
    }
    void later(std::uint32_t line, What what) {
        problem(line, Fault::not_playable_yet, {std::string{what.en}, std::string{what.de}});
    }
    bool object(const JsonValue& v, What what) {
        if (!v.is_object()) {
            both(v.line, std::format("{} must stand in brackets {{ }}, not {}", what.en, json_excerpt(v)),
                 std::format("{} muss in Klammern {{ }} stehen, nicht {}", what.de, json_excerpt(v)));
        }
        return v.is_object();
    }

    // Reports every member that is not in `known`; a file of a newer minor version may have more.
    void only(const JsonValue& v, What what, std::initializer_list<std::string_view> known) {
        for (const JsonMember& m : v.members) {
            if (std::ranges::find(known, std::string_view{m.key}) == known.end()) {
                unknown(v, m, what, {known.begin(), known.size()});
            }
        }
    }
    void unknown(const JsonValue& v, const JsonMember& m, What what, std::span<const std::string_view> known) {
        if (!room_for(problems_, newer_)) {
            return;  // it is not told any more, and the search for what was meant takes a while
        }
        const Said help = instead_of(m.key, known);
        if (const std::string_view near = nearest(m.key, known); !near.empty() && !newer_) {
            meant_.emplace(&v, near);
        }
        both(m.value.line, std::format("{} does not know \"{}\"{}", what.en, shown(m.key), help.en),
             std::format("{} kennt \"{}\" nicht{}", what.de, shown(m.key), help.de), newer_);
    }
    // Notes that the problem told last is about a member that is not there.
    void missing(const JsonValue& v, std::string_view key) {
        if (!problems_.empty()) {
            missing_.push_back({&v, std::string{key}, problems_.size() - 1});
        }
    }
    // "gaols" is told as a misspelt "goals"; that "goals" is missing is the same slip once more.
    void forget_misspelt() {
        for (auto m = missing_.rbegin(); m != missing_.rend(); ++m) {
            if (meant_.contains({m->in, m->key})) {
                problems_.erase(problems_.begin() + static_cast<std::ptrdiff_t>(m->problem));
            }
        }
    }
    // A string of the file for a message: short and printable.
    static std::string shown(std::string_view s) { return log::untrusted(s, 60); }

    // ---- simple values ----
    const JsonValue* need(const JsonValue& v, std::string_view key, What what) {
        const JsonValue* m = v.find(key);
        if (m == nullptr && room_for(problems_, false)) {
            both(v.line, std::format("{} needs \"{}\"", what.en, key), std::format("{} braucht \"{}\"", what.de, key));
            missing(v, key);
        }
        return m;
    }
    std::string text_of(const JsonValue& v, std::string_view key, std::size_t longest) {
        if (!v.is_string() || v.string.empty() || utf8_length(v.string) > longest) {
            problem(v.line, Fault::text_length, {std::string{key}, std::to_string(longest)});
            return {};
        }
        return v.string;
    }
    std::string id_of(const JsonValue& v, std::string_view key) {
        if (!v.is_string() || !is_id(v.string)) {
            both(v.line,
                 std::format("\"{}\" must be an id (a small letter, then small letters, digits and _, at most {}, no "
                             "blank), not {}",
                             key, kMaxIdLength, json_excerpt(v)),
                 std::format("\"{}\" muss eine id sein (ein kleiner Buchstabe, dann kleine Buchstaben, Ziffern und _, "
                             "höchstens {}, kein Leerzeichen und kein Umlaut), nicht {}",
                             key, kMaxIdLength, json_excerpt(v)));
            return {};
        }
        return v.string;
    }
    std::string id_in(const JsonValue& v, std::string_view key, What what) {
        const JsonValue* m = need(v, key, what);
        return m == nullptr ? std::string{} : id_of(*m, key);
    }
    std::string key_of(const JsonValue& v, std::string_view key) {
        if (!v.is_string() || !is_text_key(v.string)) {
            both(
                v.line,
                std::format("\"{}\" must be the name of a text in the folder text (small letters, digits, _ and dots), "
                            "not {}: the words themselves stand there",
                            key, json_excerpt(v)),
                std::format("\"{}\" muss der Name eines Textes im Ordner text sein (kleine Buchstaben, Ziffern, _ und "
                            "Punkte), nicht {}: Die Worte selbst stehen dort",
                            key, json_excerpt(v)));
            return {};
        }
        return v.string;
    }
    // The text key of an optional member, empty when it is absent.
    std::string key_in(const JsonValue& v, std::string_view key) {
        const JsonValue* m = v.find(key);
        return m == nullptr ? std::string{} : key_of(*m, key);
    }
    std::int64_t whole(const JsonValue& v, std::string_view key, std::int64_t low, std::int64_t high) {
        if (v.is_string()) {
            both(v.line,
                 std::format("\"{}\" must be a whole number from {} to {}, without quotation marks, not {}", key, low,
                             high, json_excerpt(v)),
                 std::format("\"{}\" muss eine ganze Zahl von {} bis {} sein, ohne Anführungszeichen, nicht {}", key,
                             low, high, json_excerpt(v)));
            return low;
        }
        if (!v.is_integer() || v.integer < low || v.integer > high) {
            problem(v.line, Fault::number_out_of_range,
                    {std::string{key}, std::to_string(low), std::to_string(high), json_excerpt(v)});
            return low;
        }
        return v.integer;
    }
    int whole_in(const JsonValue& v, std::string_view key, int high, int otherwise) {
        const JsonValue* m = v.find(key);
        return m == nullptr ? otherwise : static_cast<int>(whole(*m, key, 0, high));
    }
    int need_whole(const JsonValue& v, std::string_view key, What what, int low, int high) {
        const JsonValue* m = need(v, key, what);
        return m == nullptr ? low : static_cast<int>(whole(*m, key, low, high));
    }
    bool truth(const JsonValue& v, std::string_view key) {
        if (!v.is_bool()) {
            both(v.line,
                 std::format("\"{}\" must be true or false, without quotation marks, not {}", key, json_excerpt(v)),
                 std::format("\"{}\" muss true oder false sein, ohne Anführungszeichen, nicht {}", key,
                             json_excerpt(v)));
        }
        return v.boolean;
    }
    bool truth_in(const JsonValue& v, std::string_view key, bool otherwise) {
        const JsonValue* m = v.find(key);
        return m == nullptr ? otherwise : truth(*m, key);
    }
    // One number, or one per level.
    Number number(const JsonValue& v, std::string_view key, std::int64_t low, std::int64_t high) {
        if (!v.is_object()) {
            return same_number(whole(v, key, low, high));
        }
        const std::string name = std::format("\"{}\"", key);
        only(v, {name, name}, {"easy", "normal", "hard"});
        Number out;
        for (std::size_t i = 0; i < kLevels; ++i) {
            if (const JsonValue* m = need(v, to_string(static_cast<Level>(i)), {name, name})) {
                out.values[i] = whole(*m, key, low, high);
            }
        }
        return out;
    }
    Number number_in(const JsonValue& v, std::string_view key, std::int64_t low, std::int64_t high, Number otherwise) {
        const JsonValue* m = v.find(key);
        return m == nullptr ? otherwise : number(*m, key, low, high);
    }
    // One of a few words.
    template <class T>
    T word(const JsonValue& v, std::string_view key, Names<T> names) {
        std::string all;
        for (const auto& [name, value] : names) {
            if (v.is_string() && v.string == name) {
                return value;
            }
            all += all.empty() ? std::string{name} : std::format(", {}", name);
        }
        both(v.line, std::format("\"{}\" must be one of {}, not {}", key, all, json_excerpt(v)),
             std::format("\"{}\" kann {} sein, nicht {}", key, all, json_excerpt(v)));
        return names.begin()->second;
    }
    template <class T>
    T word_in(const JsonValue& v, std::string_view key, Names<T> names, T otherwise) {
        const JsonValue* m = v.find(key);
        return m == nullptr ? otherwise : word<T>(*m, key, names);
    }
    // The items of a list, at most `most`; an empty span after a mistake or when the member is absent.
    std::span<const JsonValue> list(const JsonValue& v, std::string_view key, std::size_t least, std::size_t most) {
        const JsonValue* m = v.find(key);
        if (m == nullptr) {
            if (least > 0 && room_for(problems_, false)) {
                both(v.line, std::format("\"{}\" is missing: a list [ ] with {} to {} entries", key, least, most),
                     std::format("\"{}\" fehlt: eine Liste [ ] mit {} bis {} Einträgen", key, least, most));
                missing(v, key);
            }
            return {};
        }
        if (!m->is_array()) {
            both(m->line, std::format("\"{}\" must be a list [ ], not {}", key, json_excerpt(*m)),
                 std::format("\"{}\" muss eine Liste [ ] sein, nicht {}", key, json_excerpt(*m)));
            return {};
        }
        if (m->items.size() < least || m->items.size() > most) {
            problem(m->line, Fault::list_length,
                    {std::string{key}, std::to_string(m->items.size()), std::to_string(least), std::to_string(most)});
            return {};
        }
        return m->items;
    }

    // ---- conditions and effects ----
    Condition condition(const JsonValue& v, int level) {
        Condition out;
        out.line = v.line;
        if (!object(v, kCondition)) {
            return out;
        }
        if (++conditions_ > kMaxConditions) {
            if (conditions_ == kMaxConditions + 1) {
                both(v.line, std::format("more than {} conditions in one map", kMaxConditions),
                     std::format("mehr als {} Bedingungen auf einer Karte", kMaxConditions));
            }
            return out;
        }
        if (level > sim::kMissionLevels) {
            both(v.line, std::format("conditions inside conditions: at most {} levels", sim::kMissionLevels),
                 std::format("Bedingungen in Bedingungen: höchstens {} Ebenen", sim::kMissionLevels));
            return out;
        }
        for (const auto& [key, kind] : Names<ConditionKind>{{"all", ConditionKind::all}, {"any", ConditionKind::any}}) {
            if (v.find(key) != nullptr) {
                only(v, kConditionGroup, {key});
                out.kind = kind;
                for (const JsonValue& part : list(v, key, 1, kMaxParts)) {
                    out.parts.push_back(condition(part, level + 1));
                }
                return out;
            }
        }
        if (v.find("some") != nullptr) {
            only(v, kConditionGroup, {"some", "count"});
            out.kind = ConditionKind::some;
            const auto parts = list(v, "some", 1, kMaxParts);
            for (const JsonValue& part : parts) {
                out.parts.push_back(condition(part, level + 1));
            }
            if (const JsonValue* m = need(v, "count", kConditionGroup)) {
                // Not more than there are; after a mistake in the list the number has nothing to be held against.
                const auto most = static_cast<std::int64_t>(parts.empty() ? kMaxParts : parts.size());
                out.amount = number(*m, "count", 1, most);
            }
            return out;
        }
        if (const JsonValue* part = v.find("not")) {
            only(v, kNotCondition, {"not"});
            out.kind = ConditionKind::negation;
            out.parts.push_back(condition(*part, level + 1));
            return out;
        }
        simple_condition(v, out);
        return out;
    }

    void simple_condition(const JsonValue& v, Condition& out) {
        const JsonValue* is = need(v, "is", kCondition);
        if (is == nullptr) {
            return;
        }
        if (is->is_string() && (is->string == "chosen" || is->string == "race_pick")) {
            unsettled_ = true;
            is->string == "chosen" ? start_.chosen(v, out) : start_.race_pick(v, out);
            return;
        }
        if (is->is_string() && is->string == "after") {
            after_condition(v, out);
            return;
        }
        const auto form = std::ranges::find_if(
            kConditions, [&](const ConditionForm& f) { return is->is_string() && is->string == f.name; });
        if (form == kConditions.end()) {
            if (is->is_string() && std::ranges::find(kLaterConditions, is->string) != kLaterConditions.end()) {
                later(is->line, Said{std::format("the condition \"{}\"", is->string),
                                     std::format("die Bedingung \"{}\"", is->string)});
            } else {
                if (!room_for(problems_, false)) {
                    return;
                }
                std::vector<std::string_view> names{"chosen", "race_pick", "after"};
                std::ranges::transform(kConditions, std::back_inserter(names), &ConditionForm::name);
                const Said help = instead_of(is->string, names, false);
                both(is->line, std::format("there is no condition {}{}", json_excerpt(*is), help.en),
                     std::format("es gibt keine Bedingung {}{}", json_excerpt(*is), help.de));
            }
            return;
        }
        const Said named{std::format("the condition \"{}\"", form->name),
                         std::format("die Bedingung \"{}\"", form->name)};
        const What what{named};
        out.kind = form->kind;
        // A field that belongs to another condition is a mistake of the author, not to be passed over.
        std::vector<std::string_view> known{"is"};
        for (const auto& [there, name] :
             {std::pair{form->who, std::string_view{"who"}},
              std::pair{form->whom || form->whom_optional, std::string_view{"whom"}},
              std::pair{form->place || form->place_optional, std::string_view{"place"}},
              std::pair{!form->amount.empty(), form->amount}, std::pair{form->of_start, std::string_view{"of_start"}},
              std::pair{form->since, std::string_view{"since"}}, std::pair{form->number, std::string_view{"number"}},
              std::pair{form->hull, std::string_view{"hull"}}, std::pair{form->treaty, std::string_view{"treaty"}},
              std::pair{form->state, std::string_view{"state"}}, std::pair{!form->ref.empty(), form->ref},
              std::pair{form->kind == ConditionKind::difficulty, std::string_view{"level"}}}) {
            if (there) {
                known.push_back(name);
            }
        }
        for (const JsonMember& m : v.members) {
            if (std::ranges::find(known, std::string_view{m.key}) == known.end()) {
                unknown(v, m, what, known);
            }
        }
        if (form->who) {
            out.who = id_in(v, "who", what);
        }
        if (form->whom || (form->whom_optional && v.find("whom") != nullptr)) {
            out.whom = id_in(v, "whom", what);
        }
        if (form->place || (form->place_optional && v.find("place") != nullptr)) {
            out.place = id_in(v, "place", what);
        }
        const JsonValue* const share = form->of_start ? v.find("of_start") : nullptr;
        if (share != nullptr) {
            constexpr std::int64_t kMostPercent = 1000;
            if (v.find(form->amount) != nullptr) {
                both(share->line,
                     std::format("{} has \"{}\" and \"of_start\": only one of them can count", what.en, form->amount),
                     std::format("{} hat \"{}\" und \"of_start\": Nur eines davon kann zählen", what.de, form->amount));
            }
            out.of_start = true;
            out.amount = number(*share, "of_start", 1, kMostPercent);
        } else if (!form->amount.empty() && !(form->amount_optional && v.find(form->amount) == nullptr)) {
            if (const JsonValue* m = need(v, form->amount, what)) {
                // Money and counters can be below 0, people cannot; a save keeps what it has.
                const bool below = form->amount == "at_least" && (saved_ || form->kind != ConditionKind::population);
                const std::int64_t low = below ? -kMaxNumber : 1;
                out.amount = number(*m, form->amount, low, kMaxNumber);
            }
        }
        if (form->number) {
            const bool building = form->kind == ConditionKind::building;
            const int high = building                                  ? kMaxBuilding
                             : form->kind == ConditionKind::technology ? kMaxTechnology
                                                                       : kMaxLeader;
            if (const JsonValue* m = v.find("number"); building && m != nullptr && m->is_array()) {
                for (const JsonValue& one : list(v, "number", 1, kMaxParts)) {  // "this one or a better one"
                    const int read = static_cast<int>(whole(one, "number", 1, high));
                    if (out.number < 0) {
                        out.number = read;
                    } else {
                        out.also.push_back(read);
                    }
                }
            } else {
                // Leaders begin with 0; technology 0 is none. In a save it may stand: nobody knows it.
                const int low = form->kind == ConditionKind::leader || (saved_ && !building) ? 0 : 1;
                out.number = need_whole(v, "number", what, low, high);
            }
        }
        if (const JsonValue* m = form->since ? v.find("since") : nullptr) {
            out.since_start = word<bool>(*m, "since", {{"start", true}});
        }
        if (form->hull) {
            out.hull = whole_in(v, "hull", kMaxHull, -1);
        }
        if (!form->ref.empty()) {
            out.ref = id_in(v, form->ref, what);
        }
        if (form->treaty) {
            if (const JsonValue* m = need(v, "treaty", what)) {
                out.treaty = word<sim::TreatyKind>(*m, "treaty",
                                                   {{"non_aggression", sim::TreatyKind::non_aggression},
                                                    {"alliance", sim::TreatyKind::alliance},
                                                    {"trade", sim::TreatyKind::trade},
                                                    {"research", sim::TreatyKind::research}});
            }
        }
        if (form->state) {
            out.state = word_in<sim::GoalState>(v, "state",
                                                {{"open", sim::GoalState::open},
                                                 {"reached", sim::GoalState::reached},
                                                 {"failed", sim::GoalState::failed}},
                                                sim::GoalState::reached);
        }
        if (form->kind == ConditionKind::difficulty) {
            if (const JsonValue* m = need(v, "level", what)) {
                out.amount = same_number(static_cast<std::int64_t>(level(*m, "level")));
            }
        }
    }
    // "after": an event, a goal or a scene, and how many turns ago at least.
    void after_condition(const JsonValue& v, Condition& out) {
        only(v, kAfter, {"is", "event", "goal", "scene", "turns"});
        out.kind = ConditionKind::since_event;
        std::size_t named = 0;
        for (const auto& [key, kind] : Names<ConditionKind>{{"event", ConditionKind::since_event},
                                                            {"goal", ConditionKind::since_goal},
                                                            {"scene", ConditionKind::since_scene}}) {
            if (const JsonValue* m = v.find(key)) {
                out.kind = kind;
                out.ref = id_of(*m, key);
                ++named;
            }
        }
        if (named != 1) {
            both(v.line, "\"after\" needs an \"event\", a \"goal\" or a \"scene\", one of them",
                 "\"after\" braucht \"event\", \"goal\" oder \"scene\", eines davon");
        }
        if (const JsonValue* m = need(v, "turns", kAfter)) {
            out.amount = number(*m, "turns", 0, kMaxNumber);
        }
    }
    Level level(const JsonValue& v, std::string_view key) {
        return word<Level>(v, key, {{"easy", Level::easy}, {"normal", Level::normal}, {"hard", Level::hard}});
    }
    Condition condition_in(const JsonValue& v, What what) {
        const JsonValue* m = need(v, "when", what);
        return m == nullptr ? Condition{} : condition(*m, 1);
    }

    // What a condition outside of a map may ask for: the answers at the start, or the story so far, too.
    enum class Knows : std::uint8_t { start, story };

    // "when" of a way or a page, "needs" of an option and "only_if": what is known when no map is played. Empty = the
    // member is not there.
    std::vector<Condition> known_condition(const JsonValue& v, std::string_view key, Knows knows) {
        const JsonValue* m = v.find(key);
        if (m == nullptr) {
            return {};
        }
        unsettled_ = true;
        std::vector<Condition> out{condition(*m, 1)};
        known_only(out.front(), key, knows);
        return out;
    }
    void known_only(const Condition& c, std::string_view key, Knows knows) {
        using enum ConditionKind;
        for (const Condition& part : c.parts) {
            known_only(part, key, knows);
        }
        if (c.asks != Asks::game || c.kind == all || c.kind == any || c.kind == negation || c.kind == some ||
            c.kind == difficulty) {
            return;
        }
        const bool story = c.kind == flag || c.kind == counter;
        if (knows == Knows::story) {
            if (!story) {
                both(c.line,
                     std::format("\"{}\" stands outside of a map: it can ask for \"flag\", \"counter\", "
                                 "\"difficulty\", \"chosen\" and \"race_pick\", not for what happens on a map (let a "
                                 "goal or an event there set a flag)",
                                 key),
                     std::format("\"{}\" steht außerhalb einer Karte: Es kann nach \"flag\", \"counter\", "
                                 "\"difficulty\", \"chosen\" und \"race_pick\" fragen, nicht nach dem, was auf einer "
                                 "Karte geschieht (lass dort ein Ziel oder ein Ereignis einen Schalter setzen)",
                                 key));
            }
            return;
        }
        if (story) {
            later(c.line, Said{std::format("a flag or a counter in \"{}\"", key),
                               std::format("ein Schalter oder ein Zähler in \"{}\"", key)});
            return;
        }
        both(c.line,
             std::format("\"{}\" is decided at the start of the campaign: it can ask for \"chosen\", \"race_pick\" and "
                         "\"difficulty\", not for what happens on a map",
                         key),
             std::format("\"{}\" wird beim Start der Kampagne entschieden: Es kann nach \"chosen\", \"race_pick\" und "
                         "\"difficulty\" fragen, nicht nach dem, was auf einer Karte geschieht",
                         key));
    }

    std::vector<Effect> effects(const JsonValue& v, std::string_view key) {
        std::vector<Effect> out;
        for (const JsonValue& e : list(v, key, 0, kMaxEffects)) {
            if (object(e, kEffect)) {
                effect(e, out);
            }
        }
        if (out.size() > sim::kMissionOrdersPerTurn) {  // more would be left out in the game
            both(v.line,
                 std::format("\"{}\" does {} things at once, at most {} are possible", key, out.size(),
                             sim::kMissionOrdersPerTurn),
                 std::format("\"{}\" tut {} Dinge auf einmal, möglich sind höchstens {}", key, out.size(),
                             sim::kMissionOrdersPerTurn));
        }
        return out;
    }

    void effect(const JsonValue& v, std::vector<Effect>& list_out) {
        const JsonValue* does = need(v, "do", kEffect);
        if (does == nullptr) {
            return;
        }
        if (!does->is_string()) {
            both(does->line, std::format("\"do\" must be the name of an effect, not {}", json_excerpt(*does)),
                 std::format("\"do\" muss der Name einer Wirkung sein, nicht {}", json_excerpt(*does)));
            return;
        }
        const std::string& name = does->string;
        const Said named{std::format("the effect \"{}\"", shown(name)), std::format("die Wirkung \"{}\"", shown(name))};
        const What what{named};
        Effect out;
        out.line = v.line;
        if (name == "message") {
            only(v, what, {"do", "from", "text"});
            out.kind = CampaignOrderKind::message;
            out.who = v.find("from") != nullptr ? id_in(v, "from", what) : std::string{};
            if (const JsonValue* m = need(v, "text", what)) {
                out.text = key_of(*m, "text");
            }
        } else if (name == "scene") {
            only(v, what, {"do", "scene"});
            out.kind = CampaignOrderKind::show_scene;
            out.ref = id_in(v, "scene", what);
        } else if (name == "show_goal") {
            only(v, what, {"do", "goal"});
            out.kind = CampaignOrderKind::show_goal;
            out.ref = id_in(v, "goal", what);
        } else if (name == "end_goal") {
            only(v, what, {"do", "goal", "state"});
            out.kind = CampaignOrderKind::end_goal;
            out.ref = id_in(v, "goal", what);
            if (const JsonValue* m = need(v, "state", what)) {
                out.state = word<sim::GoalState>(
                    *m, "state", {{"reached", sim::GoalState::reached}, {"failed", sim::GoalState::failed}});
            }
        } else if (name == "set_flag") {
            only(v, what, {"do", "variable", "value"});
            out.kind = CampaignOrderKind::set_flag;
            out.ref = id_in(v, "variable", what);
            if (const JsonValue* m = need(v, "value", what)) {
                out.amount = same_number(truth(*m, "value") ? 1 : 0);
            }
        } else if (name == "add") {
            only(v, what, {"do", "variable", "value"});
            out.kind = CampaignOrderKind::add;
            out.ref = id_in(v, "variable", what);
            if (const JsonValue* m = need(v, "value", what)) {
                out.amount = same_number(whole(*m, "value", -kMaxNumber, kMaxNumber));
            }
        } else if (name == "end_map") {
            only(v, what, {"do", "outcome"});
            out.kind = CampaignOrderKind::end_map;
            out.text = id_in(v, "outcome", what);
        } else if (name == "give_money") {
            only(v, what, {"do", "who", "amount"});
            out.kind = CampaignOrderKind::give_money;
            out.who = id_in(v, "who", what);
            if (const JsonValue* m = need(v, "amount", what)) {
                out.amount = number(*m, "amount", -kMaxNumber, kMaxNumber);
            }
        } else if (name == "reveal_star") {
            only(v, what, {"do", "who", "place"});
            out.kind = CampaignOrderKind::reveal_star;
            out.who = id_in(v, "who", what);
            out.place = id_in(v, "place", what);
        } else if (game_effect(v, name, what, out)) {
            // the effects of the game itself
        } else if (std::ranges::find(kLaterEffects, name) != kLaterEffects.end()) {
            later(does->line, what);
            return;
        } else {
            if (!room_for(problems_, false)) {
                return;
            }
            const Said help = instead_of(name, kEffects, false);
            both(does->line, std::format("there is no effect \"{}\"{}", shown(name), help.en),
                 std::format("es gibt keine Wirkung \"{}\"{}", shown(name), help.de));
            return;
        }
        if (name == "allow" || name == "forbid") {
            for (const int number : more_numbers_) {
                out.number = number;
                list_out.push_back(out);
            }
            return;
        }
        list_out.push_back(std::move(out));
    }

    // Technologies by their number, each once; one alone may stand without the brackets. Those that every race has from
    // the beginning are none that an author can lock, give or take.
    std::vector<int> technologies(const JsonValue& v, std::string_view key, std::size_t least, std::size_t most) {
        std::vector<int> out;
        const auto take = [&](const JsonValue& n) {
            const int number = static_cast<int>(whole(n, key, 1, kMaxTechnology));
            if (std::ranges::find(out, number) != out.end()) {
                both(n.line, std::format("the technology {} stands in \"{}\" twice", number, key),
                     std::format("die Technologie {} steht zweimal in \"{}\"", number, key));
            } else if (sim::start_technology(number)) {
                both(n.line,
                     std::format("every race has the technology {} from the beginning, it cannot stand in \"{}\"",
                                 number, key),
                     std::format("die Technologie {} hat jedes Volk von Anfang an, sie kann nicht in \"{}\" stehen",
                                 number, key));
            } else {
                out.push_back(number);
            }
        };
        if (const JsonValue* m = v.find(key); m != nullptr && m->is_integer() && least > 0) {
            take(*m);
            return out;
        }
        for (const JsonValue& n : list(v, key, least, most)) {
            take(n);
        }
        return out;
    }

    std::vector<int> leader_numbers(const JsonValue& v, std::string_view key, bool effect) {
        std::vector<int> out;
        if (const JsonValue* m = v.find(key); effect && m != nullptr && m->is_integer()) {
            return {static_cast<int>(whole(*m, key, 0, kMaxLeader))};
        }
        for (const JsonValue& n : list(v, key, effect ? 1 : 0, effect ? kMaxParts : kMaxLeader + 1)) {
            const int id = static_cast<int>(whole(n, key, 0, kMaxLeader));
            if (std::ranges::find(out, id) != out.end()) {
                both(n.line, std::format("leader {} stands in \"{}\" twice", id, key),
                     std::format("Anführer {} steht zweimal in \"{}\"", id, key));
            } else {
                out.push_back(id);
            }
        }
        return out;
    }

    // Ships, presents and treaties; false = none of these effects.
    bool game_effect(const JsonValue& v, std::string_view name, What what, Effect& out) {
        const auto who_and_whom = [&](std::initializer_list<std::string_view> known, CampaignOrderKind kind) {
            only(v, what, known);
            out.kind = kind;
            out.who = id_in(v, "who", what);
            out.whom = id_in(v, "whom", what);
        };
        const auto who_and_place = [&](std::initializer_list<std::string_view> known, CampaignOrderKind kind) {
            only(v, what, known);
            out.kind = kind;
            out.who = id_in(v, "who", what);
            out.place = id_in(v, "place", what);
        };
        if (name == "create_ships") {
            who_and_place({"do", "who", "place", "design", "count", "group", "hold"}, CampaignOrderKind::create_ships);
            out.design = id_in(v, "design", what);
            out.amount = number_in(v, "count", 1, sim::kMissionShipsPerOrder, same_number(1));
            out.ref = v.find("group") != nullptr ? id_in(v, "group", what) : std::string{};
            out.hold = truth_in(v, "hold", false);
        } else if (name == "game_event") {
            only(v, what, {"do", "event", "turns"});
            out.kind = CampaignOrderKind::close_roads;
            if (const JsonValue* m = need(v, "event", what)) {
                (void)word<bool>(*m, "event", {{"closed_road", true}});
            }
            if (const JsonValue* m = need(v, "turns", what)) {
                out.amount = number(*m, "turns", 1, sim::kMissionClosedTurns);
            }
        } else if (name == "remove_group") {
            only(v, what, {"do", "group"});
            out.kind = CampaignOrderKind::remove_group;
            out.ref = id_in(v, "group", what);
        } else if (name == "remove_ships") {
            only(v, what, {"do", "who"});
            out.kind = CampaignOrderKind::remove_ships;
            out.who = id_in(v, "who", what);
        } else if (name == "order") {
            only(v, what, {"do", "group", "order"});
            out.kind = CampaignOrderKind::hold_group;
            out.ref = id_in(v, "group", what);
            if (const JsonValue* m = need(v, "order", what)) {
                if (m->is_string() && (m->string == "move" || m->string == "attack_star")) {
                    later(m->line, Said{std::format("the order \"{}\"", m->string),
                                        std::format("der Befehl \"{}\"", m->string)});
                } else {
                    out.hold = word<bool>(*m, "order", {{"stay", true}, {"free", false}});
                }
            }
        } else if (name == "allow" || name == "forbid") {
            only(v, what, {"do", "kind", "number", "who"});
            out.kind = CampaignOrderKind::lock_technology;
            out.hold = name == "forbid";
            out.who = v.find("who") != nullptr ? id_in(v, "who", what) : std::string{};
            more_numbers_.clear();
            const JsonValue* const kind = need(v, "kind", what);
            if (kind != nullptr && kind->is_string() && (kind->string == "building" || kind->string == "hull")) {
                later(kind->line, Said{std::format("\"{}\" of a {}", name, kind->string),
                                       std::format("\"{}\" mit \"{}\"", name, kind->string)});
            } else if (kind != nullptr && word<bool>(*kind, "kind", {{"technology", false}, {"leader", true}})) {
                if (v.find("who") != nullptr) {
                    both(v.line, "a leader is reserved for all empires, leave out \"who\"",
                         "ein Anführer ist für alle Reiche gesperrt, lass \"who\" weg");
                }
                out.kind = CampaignOrderKind::lock_leader;
                more_numbers_ = leader_numbers(v, "number", true);
            } else if (kind != nullptr) {
                more_numbers_ = technologies(v, "number", 1, kMaxParts);
            }
        } else if (name == "give_leader") {
            only(v, what, {"do", "who", "number"});
            out.kind = CampaignOrderKind::give_leader;
            out.who = id_in(v, "who", what);
            out.number = need_whole(v, "number", what, 0, kMaxLeader);
        } else if (name == "give_technology") {
            only(v, what, {"do", "who", "number"});
            out.kind = CampaignOrderKind::give_technology;
            out.who = id_in(v, "who", what);
            out.number = need_whole(v, "number", what, saved_ ? 0 : 1, kMaxTechnology);  // the game refuses 0
        } else if (name == "give_building") {
            who_and_place({"do", "who", "place", "orbit", "number"}, CampaignOrderKind::give_building);
            out.orbit = whole_in(v, "orbit", kMaxOrbit, -1);
            out.number = need_whole(v, "number", what, 1, kMaxBuilding);
            if (!sim::building_stays(out.number)) {
                both(v.line,
                     std::format("the building {} does not stay in a colony: it changes the planet and is used up",
                                 out.number),
                     std::format("das Gebäude {} bleibt nicht in einer Kolonie: Es verändert den Planeten und ist "
                                 "dann verbraucht",
                                 out.number),
                     saved_);  // the order refuses it by itself
            }
        } else if (name == "create_colony") {
            who_and_place({"do", "who", "place", "orbit", "count"}, CampaignOrderKind::create_colony);
            out.orbit = whole_in(v, "orbit", kMaxOrbit, -1);
            out.amount = number_in(v, "count", 1, sim::kMissionPeople, same_number(1));
        } else if (name == "change_planet") {
            only(v, what, {"do", "place", "orbit", "climate", "minerals", "size"});
            constexpr int kMostClimate = 9, kMostMinerals = 4, kMostSize = 4;
            out.kind = CampaignOrderKind::change_planet;
            out.place = id_in(v, "place", what);
            out.orbit = need_whole(v, "orbit", what, 0, kMaxOrbit);
            out.number = need_whole(v, "climate", what, 0, kMostClimate);
            out.size = whole_in(v, "size", kMostSize, -1);
            out.amount = same_number(need_whole(v, "minerals", what, 0, kMostMinerals));
        } else if (name == "set_treaty") {
            who_and_whom({"do", "who", "whom", "treaty"}, CampaignOrderKind::set_treaty);
            if (const JsonValue* m = need(v, "treaty", what)) {
                out.treaty = word<sim::TreatyKind>(*m, "treaty",
                                                   {{"none", sim::TreatyKind::none},
                                                    {"non_aggression", sim::TreatyKind::non_aggression},
                                                    {"alliance", sim::TreatyKind::alliance},
                                                    {"trade", sim::TreatyKind::trade},
                                                    {"research", sim::TreatyKind::research}});
            }
        } else if (name == "declare_war") {
            who_and_whom({"do", "who", "whom"}, CampaignOrderKind::declare_war);
        } else if (name == "lock_treaty") {
            who_and_whom({"do", "who", "whom", "turns"}, CampaignOrderKind::lock_treaty);
            if (const JsonValue* m = need(v, "turns", what)) {
                out.amount = number(*m, "turns", 1, kMaxNumber);
            }
        } else if (name == "change_relation") {
            who_and_whom({"do", "who", "whom", "amount"}, CampaignOrderKind::change_relation);
            if (const JsonValue* m = need(v, "amount", what)) {
                out.amount = number(*m, "amount", -kMaxMood, kMaxMood);
            }
        } else {
            return false;
        }
        return true;
    }

    // ---- a map ----
    // The ships the author made.
    void designs(const JsonValue& v, Map& map) {
        using Kind = sim::CampaignDesign::Kind;
        for (const JsonValue& d : list(v, "designs", 0, kMaxDesigns)) {
            if (!object(d, kDesign)) {
                continue;
            }
            Design out;
            out.line = d.line;
            out.id = id_in(d, "id", kDesign);
            out.name = key_in(d, "name");
            out.parts.kind = word_in<Kind>(d, "kind",
                                           {{"warship", Kind::warship},
                                            {"colony_ship", Kind::colony_ship},
                                            {"outpost_ship", Kind::outpost_ship},
                                            {"transport", Kind::transport},
                                            {"invader", Kind::invader},
                                            {"monster", Kind::beast}},
                                           Kind::warship);
            if (out.parts.kind == Kind::warship) {
                only(d, kWarship,
                     {"id", "name", "kind", "hull", "picture", "drive", "armour", "shield", "computer", "weapons",
                      "specials"});
                warship(d, out.parts);
            } else if (out.parts.raids()) {  // as strong as the game makes them
                constexpr int kLastRaider = 4;
                const bool invader = out.parts.kind == Kind::invader;
                const std::string_view which = invader ? "hull" : "monster";
                only(d, kRaider, {"id", "name", "kind", which});
                (invader ? out.parts.hull : out.parts.monster) = need_whole(d, which, kRaider, 0, kLastRaider);
            } else {
                only(d, kOwnDesign, {"id", "name", "kind"});
            }
            map.designs.push_back(std::move(out));
        }
    }
    void warship(const JsonValue& d, sim::CampaignDesign& parts) {
        parts.hull = need_whole(d, "hull", kWarship, 0, kMaxHull);
        parts.picture = whole_in(d, "picture", kMaxPicture, 0);
        parts.drive = whole_in(d, "drive", kMaxDrive, -1);
        if (const JsonValue* m = d.find("armour")) {
            parts.armour = static_cast<int>(whole(*m, "armour", 1, kMaxArmour));
        }
        parts.shield = whole_in(d, "shield", kMaxShield, -1);
        parts.computer = whole_in(d, "computer", kMaxComputer, -1);
        std::size_t slot = 0;
        for (const JsonValue& w : list(d, "weapons", 0, parts.weapons.size())) {
            if (!object(w, kWeapon)) {
                continue;
            }
            only(w, kWeapon, {"number", "count", "arc", "mods", "ammo"});
            constexpr std::int64_t kAllMods = 0x7FFF, kMostAmmo = 20;
            sim::DesignWeaponSpec& out = parts.weapons[slot++];
            out.weapon = static_cast<std::uint8_t>(need_whole(w, "number", kWeapon, 1, kMaxWeapon));
            out.count = static_cast<std::uint8_t>(need_whole(w, "count", kWeapon, 1, kMaxStack));
            out.arc = static_cast<std::uint8_t>(word_in<int>(
                w, "arc", {{"front", 1}, {"front_wide", 2}, {"back_wide", 4}, {"back", 8}, {"all", 16}}, 1));
            out.mods = static_cast<std::uint16_t>(whole_in(w, "mods", kAllMods, 0));
            constexpr int kHeavyMount = 2, kPointDefence = 4, kBothMounts = kHeavyMount | kPointDefence;
            if ((out.mods & kBothMounts) == kBothMounts) {
                both(
                    w.find("mods")->line,
                    "\"mods\" has the heavy mount (2) and the point defence (4): a weapon is only one of them, it gets "
                    "the heavy mount",
                    "\"mods\" hat die schwere Ausführung (2) und die Raketenabwehr (4): Eine Waffe ist nur eines "
                    "davon, sie bekommt die schwere Ausführung",
                    true);
            }
            out.ammo = static_cast<std::uint8_t>(whole_in(w, "ammo", kMostAmmo, 0));
        }
        slot = 0;
        for (const JsonValue& s : list(d, "specials", 0, parts.specials.size())) {
            parts.specials[slot++] = static_cast<std::uint8_t>(whole(s, "specials", 1, kMaxSpecial));
        }
    }

    void galaxy(const JsonValue& v, Map& map) {
        const JsonValue* g = need(v, "galaxy", kMap);
        if (g == nullptr || !object(*g, kGalaxy)) {
            return;
        }
        const JsonValue* source = need(*g, "source", kGalaxy);
        if (source == nullptr) {
            return;
        }
        if (source->is_string() && source->string == "hand_made") {
            later(source->line, {"a hand-made galaxy", "eine von Hand gemachte Galaxie"});
            return;
        }
        (void)word<int>(*source, "source", {{"generated", 0}});
        only(*g, kGalaxy, {"source", "seed", "size", "age", "tech_level", "fingerprint"});
        if (const JsonValue* seed = need(*g, "seed", kGalaxy)) {
            if (!(seed->is_string() && seed->string == "random")) {
                constexpr std::int64_t kHighest = 0xFFFFFFFFLL;
                map.seed = static_cast<std::uint32_t>(whole(*seed, "seed", 0, kHighest));
            }
        }
        if (!as_chosen(*g, StartOption::size, map)) {
            map.size = need_whole(*g, "size", kGalaxy, 0, kSizes - 1);
        }
        if (!as_chosen(*g, StartOption::age, map)) {
            map.age = whole_in(*g, "age", kThree - 1, map.age);
        }
        if (!as_chosen(*g, StartOption::tech_level, map)) {
            map.tech_level = whole_in(*g, "tech_level", kThree - 1, map.tech_level);
        }
        if (const JsonValue* f = g->find("fingerprint")) {
            if (!f->is_string() || !is_fingerprint(f->string)) {
                both(f->line,
                     std::format("\"fingerprint\" must be 64 digits 0-9 a-f, with \"2-\" or \"3-\" before them or not, "
                                 "not {} (copy it from the log file of the program)",
                                 json_excerpt(*f)),
                     std::format(
                         "\"fingerprint\" muss 64 Ziffern 0-9 a-f haben, mit oder ohne \"2-\" oder \"3-\" davor, "
                         "nicht {} (kopiere es aus der Logdatei des Programms)",
                         json_excerpt(*f)));
            } else {
                map.fingerprint = f->string;
            }
        }
    }

    // Whether the field of a map with the option's name takes the player's answer.
    bool as_chosen(const JsonValue& v, StartOption option, Map& map) {
        const JsonValue* m = v.find(to_string(option));
        const bool yes = m != nullptr && StartReader::as_chosen(*m);
        map.as_chosen[static_cast<std::size_t>(option)] = yes;
        unsettled_ = unsettled_ || yes;
        return yes;
    }

    // "others": a number of empires in all, or the chosen one.
    void others(const JsonValue& v, Map& map) {
        if (const JsonValue* m = v.find("others")) {
            unsettled_ = true;
            map.others = StartReader::as_chosen(*m)
                             ? kOthersAsChosen
                             : static_cast<int>(whole(*m, "others", sim::kMinPlayers, kMaxEmpires));
        }
    }

    void empires(const JsonValue& v, Map& map) {
        // With others beside them the list may hold the player alone.
        const std::size_t least = map.others != 0 ? 1 : sim::kMinPlayers;
        for (const JsonValue& e : list(v, "empires", least, kMaxEmpires)) {
            if (!object(e, kEmpire)) {
                continue;
            }
            Empire out;
            out.line = e.line;
            out.id = id_in(e, "id", kEmpire);
            if (const JsonValue* c = need(e, "control", kEmpire)) {
                out.human = word<bool>(*c, "control", {{"computer", false}, {"human", true}});
            }
            for (const std::string_view key : {"race", "instead", "banner", "ruler", "personality"}) {
                if (const JsonValue* m = e.find(key); m != nullptr && out.human) {
                    both(m->line, std::format("\"{}\" of the human's empire: it stands in \"player\"", key),
                         std::format("\"{}\" des Spielers steht nicht hier, sondern in \"player\"", key));
                }
            }
            out.race = whole_in(e, "race", kRaces - 1, -1);
            if (e.find("instead") != nullptr) {
                unsettled_ = true;
                out.instead = whole_in(e, "instead", kRaces - 1, -1);
            }
            out.banner = whole_in(e, "banner", kBanners - 1, -1);
            out.personality = whole_in(e, "personality", kMaxPersonality, -1);
            out.ruler = key_in(e, "ruler");
            if (e.find("home") != nullptr) {
                later(e.find("home")->line, {"\"home\" of an empire", "\"home\" eines Reiches"});
            }
            only(e, kEmpire,
                 {"id", "control", "race", "instead", "banner", "ruler", "personality", "home", "knows", "lacks"});
            out.knows = technologies(e, "knows", 0, kMaxTechnology);
            out.lacks = technologies(e, "lacks", 0, kMaxTechnology);
            for (const int technology : out.lacks) {
                if (std::ranges::find(out.knows, technology) != out.knows.end()) {
                    both(e.line, std::format("the technology {} stands in \"knows\" and in \"lacks\"", technology),
                         std::format("die Technologie {} steht in \"knows\" und in \"lacks\"", technology));
                } else if (sim::government_technology(technology)) {
                    both(e.line,
                         std::format("the technology {} changes the government, so nobody can lose it (\"lacks\")",
                                     technology),
                         std::format(
                             "die Technologie {} ändert die Regierung, darum kann sie niemand verlieren (\"lacks\")",
                             technology));
                }
            }
            map.empires.push_back(std::move(out));
        }
    }

    void places(const JsonValue& v, Map& map) {
        for (const JsonValue& p : list(v, "places", 0, kMaxPlaces)) {
            if (object(p, kPlace)) {
                only(p, kPlace, {"id", "star", "name"});
                map.places.push_back({.id = id_in(p, "id", kPlace),
                                      .star = need_whole(p, "star", kPlace, 0, kMaxStar),
                                      .name = key_in(p, "name"),
                                      .line = p.line});
            }
        }
    }

    // A list of pages with a text each; `ways` = a page may be for some races only.
    std::vector<Page> pages(std::span<const JsonValue> items, What what, bool ways = true) {
        std::vector<Page> out;
        for (const JsonValue& page : items) {
            if (!object(page, what)) {
                continue;
            }
            if (const JsonValue* m = page.find("picture")) {
                later(m->line,
                      Said{std::format("\"picture\" of {}", what.en), std::format("\"picture\" ({})", what.de)});
            }
            if (const JsonValue* m = page.find("when"); m != nullptr && !ways) {
                later(m->line, Said{std::format("\"when\" of {}", what.en), std::format("\"when\" ({})", what.de)});
            }
            only(page, what, {"text", "picture", "when"});
            if (const JsonValue* m = need(page, "text", what)) {
                out.push_back({.text = key_of(*m, "text"),
                               .when = ways ? known_condition(page, "when", Knows::story) : std::vector<Condition>{},
                               .line = page.line});
            }
        }
        return out;
    }

    // Lines on the page after a map (`ends` = they can ask how it ended) or on the card.
    std::vector<CardLine> card_lines(const JsonValue& v, std::string_view key, What what, bool ends) {
        std::vector<CardLine> out;
        for (const JsonValue& l : list(v, key, 0, kMostCardLines)) {
            if (!object(l, what)) {
                continue;
            }
            if (ends) {
                only(l, what, {"on", "when", "text"});
            } else {
                only(l, what, {"when", "text"});
            }
            if (const JsonValue* m = need(l, "text", what)) {
                out.push_back({.on = ends && l.find("on") != nullptr ? id_in(l, "on", what) : std::string{},
                               .text = key_of(*m, "text"),
                               .when = known_condition(l, "when", Knows::story),
                               .line = l.line});
            }
        }
        return out;
    }

    // The names of the ranks, from the lowest one on: each needs more points than the one before.
    void ranks(const JsonValue& v, Campaign& out) {
        for (const JsonValue& r : list(v, "ranks", 0, kMostRanks)) {
            if (!object(r, kRank)) {
                continue;
            }
            only(r, kRank, {"points", "name"});
            const std::int64_t points = need_whole(r, "points", kRank, 0, kHighestRank);
            if (!out.ranks.empty() && points <= out.ranks.back().points) {
                both(r.line,
                     std::format("the ranks must rise: {} points do not stand behind {}", points,
                                 out.ranks.back().points),
                     std::format("Die Ränge müssen steigen: {} Punkte stehen nicht hinter {}", points,
                                 out.ranks.back().points));
            }
            const JsonValue* const name = need(r, "name", kRank);
            out.ranks.push_back(
                {.points = points, .name = name != nullptr ? key_of(*name, "name") : std::string{}, .line = r.line});
        }
    }

    void goals(const JsonValue& v, Map& map) {
        for (const JsonValue& g : list(v, "goals", 1, kMaxGoals)) {
            if (!object(g, kGoal)) {
                continue;
            }
            only(g, kGoal,
                 {"id", "need", "hidden", "text", "only_if", "when", "hold_turns", "until_turn", "points", "then"});
            Goal out;
            out.line = g.line;
            out.id = id_in(g, "id", kGoal);
            if (const JsonValue* m = need(g, "need", kGoal)) {
                out.required = word<bool>(*m, "need", {{"required", true}, {"optional", false}});
            }
            out.hidden = truth_in(g, "hidden", false);
            out.text = key_in(g, "text");
            out.only_if = known_condition(g, "only_if", Knows::start);
            out.when = condition_in(g, kGoal);
            out.hold_turns = number_in(g, "hold_turns", 1, kMaxNumber, out.hold_turns);
            out.until_turn = number_in(g, "until_turn", 1, kMaxNumber, out.until_turn);
            out.points = number_in(g, "points", 0, kMaxPoints, out.points);
            out.then = effects(g, "then");
            map.goals.push_back(std::move(out));
        }
    }

    void failures(const JsonValue& v, Map& map) {
        for (const JsonValue& f : list(v, "failures", 0, kMaxFailures)) {
            if (!object(f, kFailure)) {
                continue;
            }
            only(f, kFailure, {"id", "text", "only_if", "when", "hold_turns"});
            Failure out;
            out.line = f.line;
            out.id = id_in(f, "id", kFailure);
            out.text = key_in(f, "text");
            out.only_if = known_condition(f, "only_if", Knows::start);
            out.when = condition_in(f, kFailure);
            out.hold_turns = number_in(f, "hold_turns", 1, kMaxNumber, out.hold_turns);
            map.failures.push_back(std::move(out));
        }
    }

    void triggers(const JsonValue& v, Map& map) {
        for (const JsonValue& t : list(v, "triggers", 0, kMaxTriggers)) {
            if (!object(t, kEvent)) {
                continue;
            }
            only(t, kEvent, {"id", "note", "only_if", "when", "repeat_every", "then"});
            if (const JsonValue* note = t.find("note")) {
                constexpr std::size_t kLongestNote = 500;
                (void)text_of(*note, "note", kLongestNote);
            }
            Trigger out;
            out.line = t.line;
            out.id = id_in(t, "id", kEvent);
            out.only_if = known_condition(t, "only_if", Knows::start);
            out.when = condition_in(t, kEvent);
            out.repeat_every = number_in(t, "repeat_every", 1, kMaxNumber, out.repeat_every);
            (void)need(t, "then", kEvent);
            out.then = effects(t, "then");
            map.triggers.push_back(std::move(out));
        }
    }

    std::vector<Link> links(const JsonValue& v) {
        std::vector<Link> out;
        for (const JsonValue& l : list(v, "links", 1, kMaxLinks)) {
            if (!object(l, kLink)) {
                continue;
            }
            only(l, kLink, {"on", "when", "to"});
            out.push_back({.on = l.find("on") != nullptr ? id_in(l, "on", kLink) : std::string{},
                           .when = known_condition(l, "when", Knows::story),
                           .to = id_in(l, "to", kLink),
                           .line = l.line});
        }
        return out;
    }

    // ---- the guide of a map ----
    // The name of a screen (ui::Screen::name): small letters, digits and hyphens. A name no screen has never shows.
    std::string screen_of(const JsonValue& v, std::string_view key) {
        const bool good = v.is_string() && !v.string.empty() && v.string.size() <= kMaxIdLength &&
                          std::ranges::all_of(v.string, [](char c) {
                              return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
                          });
        if (!good) {
            both(v.line,
                 std::format("\"{}\" must be the name of a screen (small letters, digits, -), not {}", key,
                             json_excerpt(v)),
                 std::format("\"{}\" muss der Name eines Fensters sein (kleine Buchstaben, Ziffern, -), nicht {}", key,
                             json_excerpt(v)));
        }
        return good ? v.string : std::string{};
    }
    int job_of(const JsonValue& v, What what) {
        const JsonValue* m = need(v, "job", what);
        return m == nullptr ? -1 : word<int>(*m, "job", {{"farmer", 0}, {"worker", 1}, {"scientist", 2}});
    }
    GuideButton button_of(const JsonValue& v) {
        using B = GuideButton;
        return word<B>(v, "button",
                       {{"research", B::research},
                        {"colonies", B::colonies},
                        {"planets", B::planets},
                        {"races", B::races},
                        {"turn", B::turn},
                        {"back", B::back},
                        {"accept", B::accept},
                        {"change", B::change},
                        {"send_colony", B::send_colony},
                        {"audience", B::audience},
                        {"declare_war", B::declare_war},
                        {"leave", B::leave},
                        {"yes", B::yes},
                        {"done", B::done},
                        {"wait", B::wait},
                        {"auto", B::auto_play},
                        {"invade", B::invade},
                        {"bombard", B::bombard}});
    }
    // Build codes of ships and special items are negative.
    int guide_number(const JsonValue& v, What what) {
        constexpr std::int64_t kLow = -200, kHigh = 300;
        const JsonValue* m = need(v, "number", what);
        return m == nullptr ? -1 : static_cast<int>(whole(*m, "number", kLow, kHigh));
    }

    GuidePlace guide_place(const JsonValue& v) {
        GuidePlace out;
        out.line = v.line;
        const What what = kGuidePlace;
        if (const JsonValue* m = need(v, "on", what)) {
            out.screen = screen_of(*m, "on");
        }
        out.text = key_in(v, "text");
        using M = GuideMark;
        out.mark = word_in<M>(v, "mark",
                              {{"none", M::none},
                               {"button", M::button},
                               {"star", M::star},
                               {"fleet", M::fleet},
                               {"ships", M::ships},
                               {"line", M::line},
                               {"planet", M::planet},
                               {"empire", M::empire},
                               {"colonist", M::colonist},
                               {"job", M::job},
                               {"ship", M::ship},
                               {"near_ship", M::near_ship},
                               {"current", M::current},
                               {"radar", M::radar},
                               {"anywhere", M::anywhere}},
                              M::none);
        switch (out.mark) {
            case M::button:
                only(v, what, {"on", "text", "mark", "button"});
                if (const JsonValue* b = need(v, "button", what)) {
                    if (b->is_array()) {
                        for (const JsonValue& one : list(v, "button", 1, kMaxGuideButtons)) {
                            out.buttons.push_back(button_of(one));
                        }
                    } else {
                        out.buttons.push_back(button_of(*b));
                    }
                }
                break;
            case M::star:
                only(v, what, {"on", "text", "mark", "place"});
                out.place = id_in(v, "place", what);
                break;
            case M::fleet:
            case M::ships:
            case M::ship:
            case M::near_ship:
            case M::radar:
                only(v, what, {"on", "text", "mark", "group"});
                out.group = id_in(v, "group", what);
                break;
            case M::line:
                only(v, what, {"on", "text", "mark", "number", "place"});
                if (v.find("place") != nullptr) {
                    out.place = id_in(v, "place", what);
                } else {
                    out.number = guide_number(v, what);
                }
                break;
            case M::planet:
                only(v, what, {"on", "text", "mark", "place", "orbit"});
                out.place = id_in(v, "place", what);
                out.orbit = need_whole(v, "orbit", what, 0, kMaxOrbit);
                break;
            case M::empire:
                only(v, what, {"on", "text", "mark", "who"});
                out.who = id_in(v, "who", what);
                break;
            case M::colonist:
            case M::job:
                only(v, what, {"on", "text", "mark", "job"});
                out.job = job_of(v, what);
                break;
            case M::none:
            case M::current:
            case M::anywhere:
                only(v, what, {"on", "text", "mark"});
                break;
        }
        return out;
    }

    // "until": one of the guide's own ends, else a condition as everywhere.
    void guide_end(const JsonValue& v, GuideStep& out) {
        if (!object(v, kUntil)) {
            return;
        }
        const JsonValue* is = v.find("is");
        const std::string_view name = is != nullptr && is->is_string() ? std::string_view{is->string} : "";
        const Said named{std::format("the end \"{}\"", shown(name)), std::format("das Ende \"{}\"", shown(name))};
        const What what{named};
        const auto takes = [&](GuideEnd end, std::initializer_list<std::string_view> known) {
            only(v, what, known);
            out.end = end;
        };
        if (name == "read") {
            takes(GuideEnd::read, {"is"});
        } else if (name == "screen" || name == "left") {
            if (name == "screen") {
                takes(GuideEnd::screen, {"is", "screen"});
            } else {
                takes(GuideEnd::left, {"is", "screen", "instead"});
            }
            if (const JsonValue* m = need(v, "screen", what)) {
                out.screen = screen_of(*m, "screen");
            }
            if (const JsonValue* m = v.find("instead"); m != nullptr && name == "left") {
                out.instead = screen_of(*m, "instead");
            }
        } else if (name == "sent") {
            takes(GuideEnd::sent, {"is", "group", "place"});
            out.group = id_in(v, "group", what);
            out.place = id_in(v, "place", what);
        } else if (name == "researching") {
            takes(GuideEnd::researching, {"is", "number"});
            out.number = guide_number(v, what);
        } else if (name == "building_first") {
            takes(GuideEnd::building, {"is", "place", "number"});
            out.place = id_in(v, "place", what);
            out.number = guide_number(v, what);
        } else if (name == "works") {
            takes(GuideEnd::works, {"is", "place", "job", "count"});
            out.place = id_in(v, "place", what);
            out.job = job_of(v, what);
            out.count = need_whole(v, "count", what, 1, static_cast<int>(sim::kMissionPeople));
        } else if (name == "war_declared") {
            takes(GuideEnd::war_declared, {"is", "who"});
            out.who = id_in(v, "who", what);
        } else if (name == "beaten") {
            takes(GuideEnd::beaten, {"is", "group"});
            out.group = id_in(v, "group", what);
        } else if (name == "moved" || name == "chosen") {
            takes(name == "moved" ? GuideEnd::moved : GuideEnd::chosen, {"is"});
        } else {
            out.end = GuideEnd::condition;
            out.when.push_back(condition(v, 1));
        }
    }

    void guide(const JsonValue& v, Guide& out) {
        const JsonValue* g = v.find("guide");
        if (g == nullptr || !object(*g, kGuide)) {
            return;
        }
        only(*g, kGuide, {"only_marked", "steps"});
        out.only_marked = truth_in(*g, "only_marked", out.only_marked);
        for (const JsonValue& s : list(*g, "steps", 1, kMaxGuideSteps)) {
            if (!object(s, kGuideStep)) {
                continue;
            }
            only(s, kGuideStep, {"id", "pages", "way", "until", "look_at"});
            GuideStep step;
            step.line = s.line;
            step.id = id_in(s, "id", kGuideStep);
            for (Page& page : pages(list(s, "pages", 1, kMaxGuidePages), kGuidePage, false)) {
                step.pages.push_back(std::move(page.text));
            }
            for (const JsonValue& p : list(s, "way", 1, kMaxGuideWay)) {
                if (object(p, kGuidePlace)) {
                    step.way.push_back(guide_place(p));
                }
            }
            if (s.find("look_at") != nullptr) {
                step.look_at = id_in(s, "look_at", kGuideStep);
            }
            if (const JsonValue* until = s.find("until")) {
                guide_end(*until, step);
            }
            out.steps.push_back(std::move(step));
        }
    }

    // ---- between two maps ----
    // The effects of a sequence or an option. No map is there: only the story can change.
    std::vector<Effect> story_effects(const JsonValue& v) {
        std::vector<Effect> out = effects(v, "then");
        for (const Effect& e : out) {
            if (e.kind != CampaignOrderKind::set_flag && e.kind != CampaignOrderKind::add) {
                both(e.line,
                     "\"then\" stands outside of a map here: only \"set_flag\" and \"add\" are possible (what "
                     "happens in the galaxy belongs into \"at_start\" of the next map)",
                     "\"then\" steht hier außerhalb einer Karte: Nur \"set_flag\" und \"add\" sind möglich (was in "
                     "der Galaxie geschieht, gehört in \"at_start\" der nächsten Karte)");
            }
        }
        return out;
    }
    // Members the format has for later versions.
    void later_members(const JsonValue& v, What what, std::initializer_list<std::string_view> names) {
        for (const std::string_view name : names) {
            if (const JsonValue* m = v.find(name)) {
                later(m->line,
                      Said{std::format("\"{}\" of {}", name, what.en), std::format("\"{}\" ({})", name, what.de)});
            }
        }
    }

    // ---- somebody speaks ----
    // Where he does: "scene" names the room, "race" and "leader" say whose it is. The same members stand in "room" of a
    // scene and in a step of a sequence.
    Room room(const JsonValue& v, What what) {
        Room out;
        const JsonValue* const name = need(v, "scene", what);
        if (name == nullptr) {
            return out;
        }
        out.kind = word<RoomKind>(*name, "scene",
                                  {{"audience", RoomKind::audience},
                                   {"news", RoomKind::news},
                                   {"invaders", RoomKind::invaders},
                                   {"council", RoomKind::council},
                                   {"leader", RoomKind::leader}});
        if (out.kind == RoomKind::audience) {
            out.race = need_whole(v, "race", what, 0, kRaces - 1);
        } else if (out.kind == RoomKind::council) {
            out.race = whole_in(v, "race", kRaces - 1, -1);
        } else if (const JsonValue* m = v.find("race")) {
            both(m->line, "\"race\" is for the rooms \"audience\" and \"council\" only",
                 "\"race\" gibt es nur in den Räumen \"audience\" und \"council\"");
        }
        if (out.kind == RoomKind::leader) {
            out.leader = need_whole(v, "leader", what, 0, kMaxLeader);
        } else if (const JsonValue* m = v.find("leader")) {
            both(m->line, "\"leader\" is for the room \"leader\" only; who speaks stands in \"by\"",
                 "\"leader\" gibt es nur im Raum \"leader\"; wer spricht, steht in \"by\"");
        }
        return out;
    }

    // Who does: the id of an empire, a leader's number, or a name of the author's.
    Speaker speaker(const JsonValue& v) {
        Speaker out;
        const JsonValue* const by = v.find("by");
        if (by == nullptr) {
            return out;
        }
        if (!by->is_object()) {
            if (!by->is_string()) {
                both(by->line,
                     std::format(
                         "\"by\" must be the id of an empire, {{ \"leader\": 12 }} or {{ \"name\": \"a.text\" }}, "
                         "not {}",
                         json_excerpt(*by)),
                     std::format("\"by\" muss die id eines Reichs sein, {{ \"leader\": 12 }} oder {{ \"name\": "
                                 "\"ein.text\" }}, nicht {}",
                                 json_excerpt(*by)));
                return out;
            }
            out.empire = id_of(*by, "by");
            return out;
        }
        only(*by, kSpeaker, {"leader", "name"});
        const JsonValue* const leader = by->find("leader");
        const JsonValue* const name = by->find("name");
        if ((leader == nullptr) == (name == nullptr)) {
            both(by->line, "\"by\" needs a \"leader\" or a \"name\", one of them",
                 "\"by\" braucht \"leader\" oder \"name\", eines davon");
        } else if (leader != nullptr) {
            out.leader = static_cast<int>(whole(*leader, "leader", 0, kMaxLeader));
        } else {
            out.name = key_of(*name, "name");
        }
        return out;
    }

    // The list "scenes" at the top of the file.
    void scenes(const JsonValue& v, Campaign& out) {
        for (const JsonValue& s : list(v, "scenes", 0, kMaxScenes)) {
            if (!object(s, kScene)) {
                continue;
            }
            conditions_ = 0;
            only(s, kScene, {"id", "room", "talk", "answers"});
            Scene scene{.id = id_in(s, "id", kScene), .line = s.line};
            if (const JsonValue* m = s.find("room"); m != nullptr && object(*m, kRoom)) {
                only(*m, kRoom, {"scene", "race", "leader"});
                scene.room = room(*m, kRoom);
            }
            scene.talk = talk(s, "talk", 1);
            scene.answers = answers(s);
            out.scenes.push_back(std::move(scene));
        }
    }
    // The lines of a talk or of a reply.
    std::vector<TalkLine> talk(const JsonValue& v, std::string_view key, std::size_t least) {
        std::vector<TalkLine> out;
        for (const JsonValue& l : list(v, key, least, kMaxTalk)) {
            if (!object(l, kTalkLine)) {
                continue;
            }
            only(l, kTalkLine, {"by", "text", "when"});
            TalkLine line{.by = speaker(l), .line = l.line};
            if (const JsonValue* m = need(l, "text", kTalkLine)) {
                line.text = key_of(*m, "text");
            }
            line.when = known_condition(l, "when", Knows::story);
            out.push_back(std::move(line));
        }
        return out;
    }
    // What the player can say. Where the scene is shown decides what "needs" and "then" may be (checks.cpp).
    std::vector<SceneAnswer> answers(const JsonValue& v) {
        std::vector<SceneAnswer> out;
        for (const JsonValue& a : list(v, "answers", 0, kMaxAnswers)) {
            if (!object(a, kAnswer)) {
                continue;
            }
            only(a, kAnswer, {"id", "text", "needs", "needs_text", "reply", "then", "again", "to"});
            SceneAnswer answer{.id = id_in(a, "id", kAnswer), .line = a.line};
            if (const JsonValue* m = need(a, "text", kAnswer)) {
                answer.text = key_of(*m, "text");
            }
            if (const JsonValue* m = a.find("needs")) {
                answer.needs.push_back(condition(*m, 1));
            }
            answer.needs_text = key_in(a, "needs_text");
            closed_because(a, answer.needs.empty(), answer.needs_text.empty());
            answer.reply = talk(a, "reply", 0);
            answer.then = effects(a, "then");
            answer.again = truth_in(a, "again", false);
            if (const JsonValue* m = a.find("to")) {
                answer.to = id_of(*m, "to");
                if (answer.again) {
                    both(m->line,
                         "\"again\" and \"to\" exclude each other: the question comes back, or the talk goes on",
                         "\"again\" und \"to\" schließen sich aus: Die Frage kommt zurück, oder das Gespräch geht "
                         "weiter");
                }
            }
            out.push_back(std::move(answer));
        }
        return out;
    }
    // Whether an answer that can be closed says why.
    void closed_because(const JsonValue& v, bool always_open, bool no_text) {
        if (always_open && !no_text) {
            both(v.line, "\"needs_text\" says why an answer is closed, but this one has no \"needs\"",
                 "\"needs_text\" sagt, warum eine Antwort verschlossen ist, aber diese hat kein \"needs\"");
        } else if (!always_open && v.find("needs_text") == nullptr) {
            both(v.line, "without \"needs_text\" the player does not read why this answer is closed when it is",
                 "ohne \"needs_text\" liest der Spieler nicht, warum diese Antwort verschlossen ist, wenn sie es ist",
                 true);
        }
    }

    // One step of a sequence; what it may say depends on what it shows.
    std::optional<Step> step_of(const JsonValue& v) {
        const JsonValue* const show = need(v, "show", kStep);
        if (show == nullptr) {
            return std::nullopt;
        }
        constexpr std::array<std::string_view, 2> kLaterSteps{"picture", "video"};
        if (show->is_string() && std::ranges::find(kLaterSteps, show->string) != kLaterSteps.end()) {
            later(show->line,
                  Said{std::format("a step \"{}\"", show->string), std::format("ein Schritt \"{}\"", show->string)});
            return std::nullopt;
        }
        Step out{.line = v.line};
        out.kind = word<StepKind>(*show, "show",
                                  {{"text", StepKind::text},
                                   {"game_scene", StepKind::room},
                                   {"game_video", StepKind::clip},
                                   {"scene", StepKind::scene}});
        later_members(v, kStep, {"picture", "voice", "music", "move", "seconds"});
        out.when = known_condition(v, "when", Knows::story);
        switch (out.kind) {
            case StepKind::text:
                only(v, kStep, {"show", "text", "when", "picture", "voice", "music", "move", "seconds"});
                break;
            case StepKind::room:
                only(v, kStep,
                     {"show", "scene", "race", "leader", "by", "text", "when", "picture", "voice", "music", "move",
                      "seconds"});
                out.room = room(v, kStep);
                out.by = speaker(v);
                if (!out.by.empire.empty()) {
                    both(v.line,
                         std::format("\"by\" names the empire {}, but between two maps there is none: write "
                                     "{{ \"name\": \"a.text\" }} or {{ \"leader\": 12 }}",
                                     out.by.empire),
                         std::format("\"by\" nennt das Reich {}, aber zwischen zwei Karten gibt es keines: Schreib "
                                     "{{ \"name\": \"ein.text\" }} oder {{ \"leader\": 12 }}",
                                     out.by.empire));
                }
                break;
            case StepKind::clip:
                only(v, kStep, {"show", "clip", "text", "when", "picture", "voice", "music", "move", "seconds"});
                out.clip = clip_of(v);
                out.text = key_in(v, "text");
                return out;
            case StepKind::scene:
                only(v, kStep, {"show", "scene", "when", "picture", "voice", "music", "move", "seconds"});
                out.scene = id_in(v, "scene", kStep);
                return out;
        }
        const JsonValue* const text = need(v, "text", kStep);
        out.text = text == nullptr ? std::string{} : key_of(*text, "text");
        return out;
    }
    // The clip of a step by our own name, as its place in the list.
    int clip_of(const JsonValue& v) {
        const JsonValue* const m = need(v, "clip", kStep);
        if (m == nullptr) {
            return -1;
        }
        const std::string_view name = m->is_string() ? std::string_view{m->string} : std::string_view{};
        const auto found = std::ranges::find(kClipNames, name);
        if (found != kClipNames.end()) {
            return static_cast<int>(found - kClipNames.begin());
        }
        if (room_for(problems_, false)) {
            const Said help = instead_of(name, kClipNames);
            both(m->line, std::format("there is no clip {}{}", json_excerpt(*m), help.en),
                 std::format("es gibt keinen Film {}{}", json_excerpt(*m), help.de));
        }
        return -1;
    }

    void sequence_station(const JsonValue& v, Station& s) {
        conditions_ = 0;
        only(v, kSequence, {"id", "kind", "title", "at", "steps", "then", "links"});
        for (const JsonValue& step : list(v, "steps", 1, kMaxSteps)) {
            if (!object(step, kStep)) {
                continue;
            }
            if (auto read = step_of(step)) {
                s.sequence.steps.push_back(std::move(*read));
            }
        }
        s.sequence.then = story_effects(v);
        s.links = links(v);
        for (const Link& l : s.links) {
            if (!l.on.empty()) {
                both(l.line, "\"on\" asks for the result of a map: a sequence has none, leave it out",
                     "\"on\" fragt nach dem Ergebnis einer Karte: Eine Folge hat keines, lass es weg");
            }
        }
    }

    void fork_station(const JsonValue& v, Fork& fork) {
        conditions_ = 0;
        later_members(v, kFork, {"picture"});
        only(v, kFork, {"id", "kind", "title", "at", "text", "picture", "options"});
        fork.text = key_in(v, "text");
        const std::span<const JsonValue> options = list(v, "options", kFewestForkOptions, kMostForkOptions);
        for (const JsonValue& o : options) {
            if (!object(o, kForkOption)) {
                continue;
            }
            later_members(o, kForkOption, {"picture"});
            only(o, kForkOption, {"id", "text", "picture", "needs", "needs_text", "then", "to"});
            ForkOption out;
            out.line = o.line;
            out.id = id_in(o, "id", kForkOption);
            if (const JsonValue* m = need(o, "text", kForkOption)) {
                out.text = key_of(*m, "text");
            }
            out.needs = known_condition(o, "needs", Knows::story);
            out.needs_text = key_in(o, "needs_text");
            if (out.needs.empty() && !out.needs_text.empty()) {
                both(o.line, "\"needs_text\" says why an option is closed, but this one has no \"needs\"",
                     "\"needs_text\" sagt, warum eine Möglichkeit verschlossen ist, aber diese hat kein \"needs\"");
            } else if (!out.needs.empty() && o.find("needs_text") == nullptr) {
                both(o.line, "without \"needs_text\" the player does not read why this option is closed when it is",
                     "ohne \"needs_text\" liest der Spieler nicht, warum diese Möglichkeit verschlossen ist, wenn sie "
                     "es ist",
                     true);
            }
            out.then = story_effects(o);
            out.to = id_in(o, "to", kForkOption);
            fork.options.push_back(std::move(out));
        }
        if (!options.empty() &&
            std::ranges::none_of(fork.options, [](const ForkOption& o) { return o.needs.empty(); })) {
            both(
                v.line, "every option of this choice has \"needs\", so all of them may be closed: one must have none",
                "jede Möglichkeit dieser Entscheidung hat ein \"needs\", also können alle verschlossen sein: Eine darf "
                "keines haben");
        }
    }

    // What research may do (#2502), of the campaign or of a map.
    void research(const JsonValue& v, ResearchLimits& out) {
        const JsonValue* const m = v.find("research");
        if (m == nullptr || !object(*m, kResearch)) {
            return;
        }
        out.line = m->line;
        only(*m, kResearch, {"endless", "max_cost", "locked"});
        if (const JsonValue* e = m->find("endless")) {
            out.endless = truth(*e, "endless");
        }
        if (const JsonValue* cost = m->find("max_cost")) {
            out.max_cost = number(*cost, "max_cost", 0, kMaxNumber);
        }
        if (m->find("locked") != nullptr) {
            out.locked = technologies(*m, "locked", 0, kMaxTechnology);
        }
    }

    // What comes along into the map.
    void bring(const JsonValue& v, Bring& out) {
        out.line = v.line;
        later_members(v, kBring, {"race_picks", "relations"});
        only(v, kBring, {"money", "technologies", "leaders", "ships", "designs", "race_picks", "relations"});
        if (const JsonValue* m = v.find("money"); m != nullptr && object(*m, kBringMoney)) {
            only(*m, kBringMoney, {"percent", "max", "at_least"});
            BringMoney& money = out.money.emplace();
            constexpr int kAll = 100;
            money.percent = whole_in(*m, "percent", kAll, kAll);
            money.max = number_in(*m, "max", 0, kMaxNumber, money.max);
            money.at_least = number_in(*m, "at_least", 0, kMaxNumber, money.at_least);
            for (std::size_t i = 0; i < kLevels; ++i) {
                const std::int64_t least = money.at_least.values[i], most = money.max.values[i];
                if (least > most) {
                    both(m->line, std::format("\"at_least\" ({}) is more than \"max\" ({})", least, most),
                         std::format("\"at_least\" ({}) ist mehr als \"max\" ({})", least, most));
                    break;
                }
            }
        }
        if (const JsonValue* m = v.find("technologies"); m != nullptr && object(*m, kBringTechnologies)) {
            only(*m, kBringTechnologies, {"max_cost", "progress"});
            BringTechnologies& technologies = out.technologies.emplace();
            if (const JsonValue* cost = m->find("max_cost")) {
                technologies.max_cost = number(*cost, "max_cost", 0, kMaxNumber);
            }
            technologies.progress = word_in<bool>(*m, "progress", {{"kept", true}, {"reset", false}}, true);
        }
        out.designs = truth_in(v, "designs", false);
        constexpr What kShips{"\"ships\" in \"bring\"", "\"ships\" in \"bring\""};
        if (const JsonValue* m = v.find("ships"); m != nullptr && object(*m, kShips)) {
            only(*m, kShips, {"choose", "max_hull", "at_least", "reserve", "group"});
            auto& ships = out.ships.emplace();
            const std::size_t before = problems_.size();
            ships.choose = number_in(*m, "choose", 0, kShipLimit, ships.choose);
            ships.at_least = number_in(*m, "at_least", 0, kShipLimit, ships.at_least);
            const bool read = problems_.size() == before;  // a number that is none cannot be compared with the other
            ships.max_hull = whole_in(*m, "max_hull", kMaxHull, kMaxHull);
            if (m->find("group")) {
                ships.group = id_in(*m, "group", kShips);
            }
            if (const JsonValue* reserve = m->find("reserve")) {
                ships.reserve = id_in(*m, "reserve", kShips);
                ships.reserve_line = reserve->line;
            }
            for (std::size_t i = 0; i < kLevels; ++i) {
                if (read && ships.at_least.values[i] > ships.choose.values[i]) {
                    both(m->line, "ships: at_least exceeds choose", "Schiffe: at_least ist größer als choose");
                    break;
                }
                if (ships.at_least.values[i] > 0 && m->find("reserve") == nullptr) {
                    both(m->line, "ships: at_least needs a reserve design",
                         "Schiffe: at_least braucht einen Entwurf unter reserve");
                    break;
                }
            }
        }
        if (const JsonValue* m = v.find("leaders"); m != nullptr && object(*m, kBringLeaders)) {
            only(*m, kBringLeaders, {"choose"});
            BringLeaders& leaders = out.leaders.emplace();
            if (const JsonValue* choose = m->find("choose")) {
                leaders.choose = number(*choose, "choose", 0, kMaxLeader + 1);
            }
        }
    }

    void map_station(const JsonValue& v, Map& map) {
        conditions_ = 0;
        if (const JsonValue* m = v.find("map_of")) {
            later(m->line, {"\"map_of\" of a map", "\"map_of\" einer Karte"});
        }
        only(v, kMap, {"date",     "id",       "kind",   "map_of",           "title",       "at",       "galaxy",
                       "game",     "empires",  "others", "places",           "designs",     "research", "bring",
                       "at_start", "briefing", "goals",  "failures",         "triggers",    "guide",    "usual_victory",
                       "play_on",  "medals",   "links",  "reserved_leaders", "result_lines"});
        if (v.find("map_of") == nullptr) {
            galaxy(v, map);
            others(v, map);
            empires(v, map);
        }
        if (const JsonValue* g = v.find("game"); g != nullptr && object(*g, kGame)) {
            only(*g, kGame, {"tactical_combat", "random_events", "invaders"});
            for (const auto& [option, field] : {std::pair{StartOption::tactical_combat, &map.tactical_combat},
                                                std::pair{StartOption::random_events, &map.random_events},
                                                std::pair{StartOption::invaders, &map.invaders}}) {
                if (!as_chosen(*g, option, map)) {
                    *field = truth_in(*g, to_string(option), *field);
                }
            }
        }
        places(v, map);
        designs(v, map);
        research(v, map.research);
        map.reserved_leaders = leader_numbers(v, "reserved_leaders", false);
        if (const JsonValue* b = v.find("bring"); b != nullptr && object(*b, kBring)) {
            bring(*b, map.bring);
        }
        map.at_start = effects(v, "at_start");
        if (const JsonValue* b = v.find("briefing"); b != nullptr && object(*b, kBriefing)) {
            only(*b, kBriefing, {"scene", "pages"});
            const JsonValue* const scene = b->find("scene");
            if (scene != nullptr) {
                map.first_scene = id_of(*scene, "scene");
                map.first_scene_line = scene->line;
            }
            map.briefing =
                pages(list(*b, "pages", scene != nullptr ? std::size_t{0} : std::size_t{1}, kMaxPages), kBriefingPage);
        }
        if (const JsonValue* d = v.find("date")) {
            map.date = static_cast<int>(whole(*d, "date", kFirstDate, kLastDate));
        }
        goals(v, map);
        failures(v, map);
        triggers(v, map);
        guide(v, map.guide);
        if (const JsonValue* p = v.find("play_on")) {
            map.play_on = truth(*p, "play_on");
        }
        map.usual_victory_wins = word_in<bool>(v, "usual_victory", {{"off", false}, {"wins_map", true}}, false);
        if (const JsonValue* m = v.find("medals"); m != nullptr && object(*m, kMedals)) {
            only(*m, kMedals, {"gold_turns", "silver_turns"});
            map.gold_turns = number_in(*m, "gold_turns", 1, kMaxNumber, map.gold_turns);
            map.silver_turns = number_in(*m, "silver_turns", 1, kMaxNumber, map.silver_turns);
        }
        map.result_lines = card_lines(v, "result_lines", kResultLine, true);
    }

    void ending_station(const JsonValue& v, Ending& ending) {
        conditions_ = 0;
        if (const JsonValue* m = v.find("steps")) {
            later(m->line, {"\"steps\" of an ending", "\"steps\" eines Endes"});
        }
        only(v, kEnding, {"id", "kind", "title", "at", "result", "points", "steps", "epilogue", "card_lines"});
        if (const JsonValue* m = need(v, "result", kEnding)) {
            ending.victory = word<bool>(*m, "result", {{"victory", true}, {"defeat", false}});
        }
        ending.points = number_in(v, "points", 0, kMaxPoints, ending.points);
        ending.epilogue = pages(list(v, "epilogue", 0, kMaxEpilogue), kEpilogueText);
        ending.card_lines = card_lines(v, "card_lines", kCardLine, false);
    }

    void station(const JsonValue& v, Campaign& out) {
        if (!object(v, kStation)) {
            return;
        }
        Station s;
        s.line = v.line;
        s.id = id_in(v, "id", kStation);
        station_ = s.id;
        if (const JsonValue* m = need(v, "title", kStation)) {
            s.title = key_of(*m, "title");
        }
        if (v.find("at") != nullptr) {
            // The place in the chart is the editor's; only its form is checked.
            constexpr std::int64_t kFarthest = 1000;
            for (const JsonValue& n : list(v, "at", 2, 2)) {
                (void)whole(n, "at", -kFarthest, kFarthest);
            }
        }
        const JsonValue* kind = need(v, "kind", kStation);
        if (kind == nullptr) {
            // told already
        } else {
            s.kind = word<StationKind>(*kind, "kind",
                                       {{"map", StationKind::map},
                                        {"ending", StationKind::ending},
                                        {"sequence", StationKind::sequence},
                                        {"choice", StationKind::fork}});
            switch (s.kind) {
                case StationKind::map:
                    map_station(v, s.map);
                    s.links = links(v);
                    break;
                case StationKind::ending:
                    ending_station(v, s.ending);
                    break;
                case StationKind::sequence:
                    sequence_station(v, s);
                    break;
                case StationKind::fork:
                    fork_station(v, s.fork);
                    break;
            }
        }
        station_.clear();
        out.stations.push_back(std::move(s));
    }

    // ---- the head of the file ----
    void format(const JsonValue& v) {
        if (const JsonValue* f = need(v, "format", kFile); f != nullptr && f->string != kFormatName) {
            both(f->line, std::format("\"format\" must be \"{}\", not {}", kFormatName, json_excerpt(*f)),
                 std::format("\"format\" muss \"{}\" sein, nicht {}", kFormatName, json_excerpt(*f)));
        }
        const JsonValue* f = need(v, "format_version", kFile);
        if (f == nullptr) {
            return;
        }
        const auto numbers = format_version(v);
        if (!numbers) {
            both(f->line,
                 std::format("\"format_version\" must be like \"{}.{}\", with quotation marks, not {}", kFormatMajor,
                             kFormatMinor, json_excerpt(*f)),
                 std::format("\"format_version\" muss wie \"{}.{}\" aussehen, mit Anführungszeichen, nicht {}",
                             kFormatMajor, kFormatMinor, json_excerpt(*f)));
            return;
        }
        const auto [major, minor] = *numbers;
        if (major != kFormatMajor) {
            problem(f->line, Fault::other_format, {f->string});
        } else if (minor > kFormatMinor) {
            newer_ = true;
            problem(f->line, Fault::newer_format, {f->string}, true);
        }
    }

    void package(const JsonValue& v, Campaign& out) {
        const JsonValue* p = need(v, "package", kFile);
        if (p == nullptr || !object(*p, kPackage)) {
            return;
        }
        const What what = kPackage;
        only(*p, what,
             {"id", "version", "title", "summary", "cover", "authors", "based_on", "licence", "languages",
              "default_language", "needs_game", "needs_mods"});
        if (const JsonValue* m = need(*p, "id", what)) {
            constexpr std::size_t kLongestId = 80;
            const std::string id = text_of(*m, "id", kLongestId);
            const bool letters = std::ranges::all_of(
                id, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.'; });
            const bool dots = id.find('.') != std::string::npos && !id.starts_with('.') && !id.ends_with('.') &&
                              id.find("..") == std::string::npos;
            if (!id.empty() && !(letters && dots)) {
                both(m->line,
                     std::format("\"id\" must be like \"name.of-campaign\" (small letters, digits, - and at "
                                 "least one dot), not {}",
                                 json_excerpt(*m)),
                     std::format("\"id\" muss wie \"name.der-kampagne\" aussehen (kleine Buchstaben, Ziffern, - und "
                                 "mindestens ein Punkt), nicht {}",
                                 json_excerpt(*m)));
            } else {
                out.id = id;
            }
        }
        if (const JsonValue* m = need(*p, "version", what)) {
            if (!m->is_string() || !version_numbers(m->string)) {
                both(m->line, std::format("\"version\" must be like \"1.0.0\", not {}", json_excerpt(*m)),
                     std::format("\"version\" muss wie \"1.0.0\" aussehen, nicht {}", json_excerpt(*m)));
            } else {
                out.version = m->string;
            }
        }
        if (const JsonValue* m = need(*p, "title", what)) {
            out.title = key_of(*m, "title");
        }
        out.summary = key_in(*p, "summary");
        if (const JsonValue* m = need(*p, "licence", what)) {
            out.licence = text_of(*m, "licence", kLongestName);
        }
        constexpr std::size_t kMostAuthors = 50, kMostLanguages = 30, kMostNames = 20, kLongestSource = 200;
        for (const JsonValue& a : list(*p, "authors", 1, kMostAuthors)) {
            if (object(a, kAuthor)) {
                only(a, kAuthor, {"name", "role"});
                Author author;
                if (const JsonValue* m = need(a, "name", kAuthor)) {
                    author.name = text_of(*m, "name", kLongestName);
                }
                if (const JsonValue* m = a.find("role")) {
                    author.role = text_of(*m, "role", kLongestName);
                }
                out.authors.push_back(std::move(author));
            }
        }
        for (const JsonValue& b : list(*p, "based_on", 0, kMostNames)) {
            (void)text_of(b, "based_on", kLongestSource);
        }
        for (const JsonValue& l : list(*p, "languages", 1, kMostLanguages)) {
            std::string code = language(l, "languages");
            if (!code.empty() && std::ranges::find(out.languages, code) != out.languages.end()) {
                if (!saved_) {
                    both(l.line, std::format("\"languages\" has the value {} twice", json_excerpt(l)),
                         std::format("\"languages\" hat den Wert {} zweimal", json_excerpt(l)));
                }
                continue;
            }
            out.languages.push_back(std::move(code));
        }
        if (const JsonValue* m = need(*p, "default_language", what)) {
            out.default_language = language(*m, "default_language");
            if (!out.default_language.empty() &&
                std::ranges::find(out.languages, out.default_language) == out.languages.end()) {
                problem(m->line, Fault::no_default_language, {out.default_language});
            }
        }
        if (const JsonValue* m = p->find("cover")) {
            later(m->line, {"\"cover\"", "\"cover\""});
        }
        if (const JsonValue* m = p->find("needs_mods"); m != nullptr && !(m->is_array() && m->items.empty())) {
            later(m->line, {"\"needs_mods\"", "\"needs_mods\""});
        }
        if (const JsonValue* m = p->find("needs_game")) {
            const auto wanted = m->is_string() ? version_numbers(m->string) : std::nullopt;
            const Version own = openmoo2::version();
            if (!wanted) {
                both(m->line, std::format("\"needs_game\" must be like \"1.0.0\", not {}", json_excerpt(*m)),
                     std::format("\"needs_game\" muss wie \"1.0.0\" aussehen, nicht {}", json_excerpt(*m)));
            } else if (*wanted > std::array{own.major, own.minor, own.patch}) {
                both(m->line,
                     std::format("the campaign was made for OpenMOO2 {}, this is {}.{}.{}", m->string, own.major,
                                 own.minor, own.patch),
                     std::format("die Kampagne ist für OpenMOO2 {} gemacht, das hier ist {}.{}.{}", m->string,
                                 own.major, own.minor, own.patch),
                     true);
            }
        }
    }
    std::string language(const JsonValue& v, std::string_view key) {
        if (!v.is_string() || !is_language(v.string)) {
            both(v.line, std::format("\"{}\" must be like \"en\" or \"pt-BR\", not {}", key, json_excerpt(v)),
                 std::format("\"{}\" muss wie \"de\" oder \"pt-BR\" aussehen, nicht {}", key, json_excerpt(v)));
            return {};
        }
        return v.string;
    }

    void player(const JsonValue& v, Campaign& out) {
        const JsonValue* p = need(v, "player", kFile);
        if (p == nullptr || !object(*p, kPlayer)) {
            return;
        }
        only(*p, kPlayer, {"race", "own_race", "banner", "ruler", "screens"});
        out.new_game_screens = word_in<bool>(*p, "screens", {{"none", false}, {"new_game", true}}, false);
        if (const JsonValue* m = need(*p, "race", kPlayer)) {
            out.race = begins_with(*m, StartOption::race, out);
        }
        if (const JsonValue* m = p->find("own_race"); m != nullptr && object(*m, kOwnRaceWords)) {
            start_.own_race(*m, out.open.own);
            if (out.open.at(StartOption::race).said() && !out.open.at(StartOption::race).allows(kOwnRace)) {
                both(m->line, "\"own_race\" is only for a campaign whose \"race\" can be \"own\"",
                     "\"own_race\" gibt es nur in einer Kampagne, deren \"race\" auch \"own\" sein kann");
            }
        }
        if (const JsonValue* m = p->find("banner")) {
            out.banner = begins_with(*m, StartOption::banner, out);
        }
        if (const JsonValue* m = p->find("ruler")) {
            out.ask_ruler = m->is_string() && m->string == "ask";
            out.ruler = out.ask_ruler ? std::string{} : key_of(*m, "ruler");
        }
    }

    // Reads an option of the start; the value the campaign has until somebody chooses (of an own race a picture).
    int begins_with(const JsonValue& v, StartOption option, Campaign& out) {
        Open& open = out.open.at(option);
        start_.option(v, option, open);
        unsettled_ = unsettled_ || open.asked() || open.drawn || open.begins == kOwnRace;
        return option == StartOption::race && open.begins == kOwnRace ? 0 : open.begins;
    }

    // "choices": what the maps take with "as_chosen".
    void choices(const JsonValue& v, Campaign& out) {
        const JsonValue* c = v.find("choices");
        if (c == nullptr || !object(*c, kChoices)) {
            return;
        }
        only(*c, kChoices, {"size", "age", "players", "tech_level", "tactical_combat", "random_events", "invaders"});
        for (std::size_t i = static_cast<std::size_t>(StartOption::size); i < kStartOptions; ++i) {
            const auto option = static_cast<StartOption>(i);
            if (const JsonValue* m = c->find(to_string(option))) {
                (void)begins_with(*m, option, out);
            }
        }
    }

    // "start": a station, or ways to several, of which the last has no condition.
    void start(const JsonValue& v, Campaign& out) {
        const JsonValue* s = need(v, "start", kFile);
        if (s == nullptr) {
            return;
        }
        if (!s->is_array()) {
            out.start = id_of(*s, "start");
            out.start_line = s->line;
            return;
        }
        unsettled_ = true;
        conditions_ = 0;
        const std::span<const JsonValue> ways = list(v, "start", 2, kMaxChoiceValues);
        for (const JsonValue& w : ways) {
            if (!object(w, kStartWay)) {
                continue;
            }
            only(w, kStartWay, {"when", "to"});
            Link way{.when = known_condition(w, "when", Knows::start), .to = id_in(w, "to", kStartWay), .line = w.line};
            const bool last = &w == &ways.back();
            if (last != way.when.empty()) {
                both(w.line, "the ways of \"start\" need a \"when\" each, only the last one has none",
                     "jeder Weg von \"start\" braucht ein \"when\", nur der letzte hat keines");
            }
            if (last) {
                out.start = way.to;
                out.start_line = way.line;
            } else {
                out.start_ways.push_back(std::move(way));
            }
        }
    }

    void difficulty(const JsonValue& v, Campaign& out) {
        const JsonValue* d = v.find("difficulty");
        if (d == nullptr || !object(*d, kDifficulty)) {
            return;
        }
        only(*d, kDifficulty, {"levels", "game_levels", "change"});
        const JsonValue* const levels = d->find("levels");
        if (levels != nullptr) {
            start_.levels(*levels, out.open.levels);
        }
        if (const JsonValue* g = d->find("game_levels"); g != nullptr && g->is_string() && g->string == "ask") {
            (void)begins_with(*g, StartOption::game_level, out);
            if (levels != nullptr) {
                both(levels->line,
                     "\"levels\" and \"game_levels\": \"ask\" exclude each other: with \"ask\" the window offers the "
                     "five levels of the game",
                     "\"levels\" und \"game_levels\": \"ask\" schließen sich aus: Mit \"ask\" bietet das Fenster die "
                     "fünf Stufen des Spiels an");
            }
        } else if (g != nullptr) {
            const Number n = number(*g, "game_levels", 0, kGameLevels - 1);
            for (std::size_t i = 0; i < kLevels; ++i) {
                out.game_levels[i] = static_cast<int>(n.values[i]);
            }
        }
        out.level_changes = word_in<bool>(*d, "change", {{"between_maps", true}, {"never", false}}, true);
    }

    // The preset and the options on top of it, as the ids of the rule registry; with a minus one that is taken away.
    void rules(const JsonValue& v, Campaign& out) {
        const auto registry = sim::rule_option_registry();
        sim::RulePreset preset = sim::RulePreset::recommended;
        const JsonValue* r = v.find("rules");
        if (r != nullptr && object(*r, kRules)) {
            only(*r, kRules, {"preset", "options", "open"});
            if (const JsonValue* open = r->find("open")) {
                unsettled_ = true;
                start_.rules(*open, out.open);
            }
            preset = word_in<sim::RulePreset>(
                *r, "preset", {{"recommended", sim::RulePreset::recommended}, {"none", sim::RulePreset::none}}, preset);
            constexpr std::size_t kMostOptions = 200, kLongestOption = 80;
            for (const JsonValue& o : list(*r, "options", 0, kMostOptions)) {
                std::string id = text_of(o, "options", kLongestOption);
                if (id.empty()) {
                    continue;
                }
                const bool off = id.starts_with('-');
                id.erase(0, off ? 1 : 0);
                if (sim::classic_only(id)) {
                    continue;
                }
                const sim::RuleOptionDef* def = sim::find_rule_option(registry, id);
                if (def == nullptr || !sim::selectable_in(*def, sim::RuleMode::remake)) {
                    both(o.line,
                         std::format("the rule option {} {}", shown(id),
                                     def == nullptr ? "does not exist" : "cannot be switched on yet"),
                         std::format("die Regel {} {}", shown(id),
                                     def == nullptr ? "gibt es nicht" : "lässt sich noch nicht einschalten"));
                } else {
                    (off ? out.options_off : out.options_on).push_back(id);
                }
            }
        }
        // Two that exclude each other (fewer and more planets): one would win without a word. Only a warning, for a
        // game that was saved with such a campaign goes on.
        std::vector<std::string> wanted = out.options_on;
        std::erase_if(wanted, [&](const std::string& id) { return std::ranges::count(out.options_off, id) != 0; });
        if (const auto fits = sim::validate_rule_options(registry, sim::RuleMode::remake, wanted); !fits) {
            both(r != nullptr ? r->line : 0, fits.error(),
                 std::format("diese Regeln passen nicht zusammen ({})", fits.error()), true);
        }
        // "none" means the rules of the original, not its slips in the windows: what the Remake always did stays
        // (#1030).
        std::vector<std::string> all = preset == sim::RulePreset::none
                                           ? sim::read_saved_options(registry, {})
                                           : sim::preset_options(registry, sim::RuleMode::remake, preset);
        all.insert(all.end(), out.options_on.begin(), out.options_on.end());
        std::erase_if(all, [&](const std::string& id) { return std::ranges::count(out.options_off, id) != 0; });
        std::ranges::sort(all);
        all.erase(std::ranges::unique(all).begin(), all.end());
        out.rule_options = std::move(all);
        out.recommended_rules = preset == sim::RulePreset::recommended;
    }

    void variables(const JsonValue& v, Campaign& out) {
        for (const JsonValue& e : list(v, "variables", 0, kMaxVariables)) {
            if (!object(e, kVariable)) {
                continue;
            }
            Variable var;
            var.line = e.line;
            var.id = id_in(e, "id", kVariable);
            if (const JsonValue* m = need(e, "type", kVariable)) {
                var.counter = word<bool>(*m, "type", {{"flag", false}, {"counter", true}});
            }
            const JsonValue* start = e.find("start");
            if (var.counter) {
                only(e, kCounter, {"id", "type", "min", "max", "start", "show", "bar"});
                var.min = e.find("min") != nullptr ? whole(*e.find("min"), "min", -kMaxNumber, kMaxNumber) : 0;
                var.max = e.find("max") != nullptr ? whole(*e.find("max"), "max", -kMaxNumber, kMaxNumber) : kMaxNumber;
                if (var.min > var.max) {
                    both(e.line,
                         std::format("the counter {} goes from {} to {}: \"min\" must be the smaller number", var.id,
                                     var.min, var.max),
                         std::format("der Zähler {} geht von {} bis {}: \"min\" muss die kleinere Zahl sein", var.id,
                                     var.min, var.max));
                    var.max = var.min;
                }
                var.start = start != nullptr ? whole(*start, "start", var.min, var.max)
                                             : std::clamp<std::int64_t>(0, var.min, var.max);
                var.show = key_in(e, "show");
                var.bar = truth_in(e, "bar", false);
                if (var.bar && var.show.empty()) {
                    both(
                        e.line,
                        std::format("the counter {} has a \"bar\" but no \"show\": only a counter with a name is shown",
                                    var.id),
                        std::format("der Zähler {} hat \"bar\", aber kein \"show\": Nur ein Zähler mit Namen wird "
                                    "gezeigt",
                                    var.id));
                } else if (var.bar && (e.find("max") == nullptr || var.max < 1)) {
                    both(e.line,
                         std::format("the bar of the counter {} needs a \"max\" above 0: there it is full", var.id),
                         std::format("der Balken des Zählers {} braucht ein \"max\" über 0: Dort ist er voll", var.id));
                }
            } else {
                only(e, kFlag, {"id", "type", "start"});
                var.start = start != nullptr && truth(*start, "start") ? 1 : 0;
            }
            out.variables.push_back(std::move(var));
        }
    }

    void whole_file(const JsonValue& v, Campaign& out) {
        format(v);
        only(v, kFile,
             {"$schema", "format", "format_version", "package", "start", "saving", "play_on", "player", "difficulty",
              "rules", "choices", "variables", "script", "research", "scenes", "nodes", "ranks"});
        package(v, out);
        start(v, out);
        out.saving =
            word_in<Saving>(v, "saving", {{"any_time", Saving::any_time}, {"never", Saving::never}}, Saving::any_time);
        out.play_on = truth_in(v, "play_on", true);
        player(v, out);
        difficulty(v, out);
        rules(v, out);
        choices(v, out);
        variables(v, out);
        research(v, out.research);
        if (const JsonValue* m = v.find("script")) {
            out.script = m->is_string() ? m->string : std::string{};
            if (out.script != kScriptFile) {
                both(m->line, std::format("\"script\" must be \"{}\", not {}", kScriptFile, json_excerpt(*m)),
                     std::format("\"script\" muss \"{}\" sein, nicht {}", kScriptFile, json_excerpt(*m)));
            }
        }
        ranks(v, out);
        scenes(v, out);
        for (const JsonValue& s : list(v, "nodes", 1, kMaxStations)) {
            station(s, out);
        }
        const TooManyEffects over = fill_answer_effects(out);
        for (const std::size_t n : over.maps) {
            station_ = out.stations[n].id;
            both(out.stations[n].line,
                 std::format("the answers of this map have more than {} effects together", kMaxAnswerEffects),
                 std::format("Die Antworten dieser Karte haben zusammen mehr als {} Wirkungen", kMaxAnswerEffects));
        }
        station_.clear();
        if (over.together) {
            both(out.stations[*over.together].line,
                 std::format("the answers of all maps and sequences have more than {} effects together; a scene counts "
                             "for each of them that shows it",
                             kMaxAllAnswerEffects),
                 std::format("Die Antworten aller Karten und Folgen haben zusammen mehr als {} Wirkungen; eine Szene "
                             "zählt bei jeder, die sie zeigt",
                             kMaxAllAnswerEffects));
        }
        if (const AnswerConditions conditions = answer_conditions(out); conditions.over) {
            both(out.stations[*conditions.over].line,
                 std::format("the answers of all maps and sequences have more than {} conditions together; a scene "
                             "counts for each of them that shows it",
                             kMaxAllAnswerConditions),
                 std::format("Die Antworten aller Karten und Folgen haben zusammen mehr als {} Bedingungen; eine Szene "
                             "zählt bei jeder, die sie zeigt",
                             kMaxAllAnswerConditions));
        }
        out.unsettled = unsettled_;
    }

    static constexpr std::int64_t kMaxPoints = 1'000'000;
    static constexpr int kHighestRank = 1'000'000'000;
    static constexpr std::size_t kLongestName = 80;
    std::string_view file_;
    std::vector<Problem>& problems_;
    std::string station_{};
    std::size_t conditions_ = 0;       // of the map that is read
    bool saved_;                       // the files of a saved game (FilesFrom)
    bool newer_ = false;               // a newer minor version: unknown members are only warnings
    bool unsettled_ = false;           // Campaign::unsettled
    std::vector<int> more_numbers_{};  // the technologies or leaders of the effect
    StartReader start_;
    // Members that were told as missing, and those that a misspelt name meant.
    struct Missing {
        const JsonValue* in;
        std::string key;
        std::size_t problem;  // its place in problems_
    };
    std::vector<Missing> missing_{};
    std::set<std::pair<const JsonValue*, std::string>> meant_{};
};

}  // namespace

bool is_id(std::string_view s) noexcept {
    return !s.empty() && s.size() <= kMaxIdLength && s.front() >= 'a' && s.front() <= 'z' &&
           std::ranges::all_of(s, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

std::optional<FormatVersion> format_version(const JsonValue& file) {
    const JsonValue* v = file.find("format_version");
    const std::size_t dot = v != nullptr && v->is_string() ? v->string.find('.') : std::string::npos;
    if (dot == std::string::npos) {
        return std::nullopt;
    }
    const std::string_view text = v->string, before = text.substr(0, dot), behind = text.substr(dot + 1);
    if (!is_digits(before) || !is_digits(behind)) {
        return std::nullopt;
    }
    FormatVersion out;
    (void)std::from_chars(before.data(), before.data() + before.size(), out.major);
    (void)std::from_chars(behind.data(), behind.data() + behind.size(), out.minor);
    return out;
}

bool is_text_key(std::string_view s) noexcept {
    if (s.empty() || s.size() > kMaxKeyLength || s.front() == '.' || s.back() == '.' ||
        s.find("..") != std::string_view::npos) {
        return false;
    }
    return std::ranges::all_of(
        s, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.'; });
}

bool is_language(std::string_view s) noexcept {
    const auto small = [](char c) { return c >= 'a' && c <= 'z'; };
    const auto capital = [](char c) { return c >= 'A' && c <= 'Z'; };
    return (s.size() == 2 && small(s[0]) && small(s[1])) ||
           (s.size() == 5 && small(s[0]) && small(s[1]) && s[2] == '-' && capital(s[3]) && capital(s[4]));
}

std::string_view to_string(Level level) noexcept {
    static constexpr std::array<std::string_view, kLevels> kNames{"easy", "normal", "hard"};
    return kNames[static_cast<std::size_t>(level) % kLevels];
}

std::optional<Level> parse_level(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kLevels; ++i) {
        if (to_string(static_cast<Level>(i)) == name) {
            return static_cast<Level>(i);
        }
    }
    return std::nullopt;
}

Problem numbered(Fault fault, std::vector<std::string> values, std::string file, std::uint32_t line,
                 std::string station, bool warning) {
    Said words = fault_words(fault, values, station);
    return {.warning = warning,
            .file = std::move(file),
            .line = line,
            .station = std::move(station),
            .text = std::move(words.en),
            .text_de = std::move(words.de),
            .fault = fault,
            .values = std::move(values)};
}

std::string Problem::sentence(bool german) const {
    const bool de = german && !text_de.empty();
    std::string out = file;
    if (line != 0) {
        out += std::format(", {} {}", de ? "Zeile" : "line", line);
    }
    if (!station.empty()) {
        out += std::format(", {} {}", de ? "Station" : "station", station);
    }
    return out + ": " + (de ? text_de : text);
}

const Station* Campaign::station(std::string_view wanted) const noexcept {
    const auto found = std::ranges::find(stations, wanted, &Station::id);
    return found == stations.end() ? nullptr : &*found;
}

const Scene* Campaign::scene(std::string_view wanted) const noexcept {
    const auto found = std::ranges::find(scenes, wanted, &Scene::id);
    return found == scenes.end() ? nullptr : &*found;
}

ReadResult read_campaign(std::string_view json, std::string_view file, FilesFrom from) {
    ReadResult out;
    if (json.size() > kMaxTextFile) {
        out.problems.push_back(numbered(
            Fault::file_too_large, {std::to_string(json.size()), std::to_string(kMaxTextFile)}, std::string{file}));
        return out;
    }
    auto campaign = Reader{file, out.problems, from}.read(json);
    const auto mistakes = [&] {
        return std::ranges::any_of(out.problems, [](const Problem& p) { return !p.warning; });
    };
    // The links and names are looked at once every part could be read; else one mistake would be told many times.
    if (campaign && !mistakes()) {
        check_campaign(*campaign, file, out.problems, from);
    }
    if (campaign && !mistakes()) {
        out.campaign = std::move(campaign);
    }
    OPENMOO2_LOG_DEBUG("campaign", "{}: {} bytes read, {} problems, usable={}", log::untrusted(file), json.size(),
                       out.problems.size(), out.campaign.has_value());
    return out;
}

}  // namespace openmoo2::campaign
