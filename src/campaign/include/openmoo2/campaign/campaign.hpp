// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A single-player campaign as its author wrote it (docs/design/campaign.md, issue #620; Remake only): the model of
// campaign.json, its strict reader with all checks, and the rules of a map made from it for the simulation.
//
// The files come from strangers: every size is limited, every mistake is a sentence with file, line, station and value,
// and nothing in them can crash the program. What the format knows but this version cannot play yet (sequences,
// choices, some conditions and effects) is refused with a sentence of its own.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/mission.hpp"

namespace openmoo2::campaign {

inline constexpr std::string_view kFormatName = "openmoo2-campaign";
inline constexpr int kFormatMajor = 1;
inline constexpr int kFormatMinor = 0;

// Limits of design section 13.
inline constexpr std::size_t kMaxStations = 200, kMaxVariables = 256, kMaxLinks = 16, kMaxGoals = 12, kMaxFailures = 12,
                             kMaxTriggers = 200, kMaxPlaces = 64, kMaxEffects = 64, kMaxParts = 16,
                             kMaxConditions = 1000, kMaxPages = 10, kMaxEpilogue = 30, kMaxEmpires = 8,
                             kMaxDesigns = 40, kMaxGroups = 64;
inline constexpr std::size_t kMaxIdLength = 40, kMaxKeyLength = 120;
inline constexpr std::int64_t kMaxNumber = 1'000'000'000;
inline constexpr std::size_t kMaxProblems = 50;  // so many mistakes and so many warnings are told

// How hard the player wants it.
enum class Level : std::uint8_t { easy, normal, hard };
inline constexpr std::size_t kLevels = 3;
[[nodiscard]] std::string_view to_string(Level level) noexcept;
[[nodiscard]] std::optional<Level> parse_level(std::string_view name) noexcept;

// A number, or one per level.
struct Number {
    std::array<std::int64_t, kLevels> values{};
    [[nodiscard]] std::int64_t at(Level level) const noexcept { return values[static_cast<std::size_t>(level)]; }
};
[[nodiscard]] constexpr Number same_number(std::int64_t value) noexcept {
    return {{value, value, value}};
}

// ---- the model; `line` = the line in campaign.json ----

// A condition with the author's ids; the kinds are the simulation's.
struct Condition {
    sim::ConditionKind kind = sim::ConditionKind::all;
    std::string who{}, whom{}, place{};
    std::string ref{};  // the variable, the goal or the ship group
    int number = -1;
    int hull = -1;
    Number amount = same_number(1);
    sim::GoalState state = sim::GoalState::reached;
    sim::TreatyKind treaty = sim::TreatyKind::non_aggression;
    std::vector<Condition> parts{};
    std::uint32_t line = 0;
};
// An effect with the author's ids; the kinds are the orders of the simulation.
struct Effect {
    sim::CampaignOrderKind kind = sim::CampaignOrderKind::message;
    std::string who{}, whom{}, place{};
    std::string ref{};     // the variable, the goal or the ship group
    std::string design{};  // create_ships
    std::string text{};    // the text key, or the name of the result
    int number = -1;       // technology or building
    int orbit = -1;        // place of the planet at the star, 0..4 from the inside
    Number amount{};
    bool hold = false;
    sim::GoalState state = sim::GoalState::reached;
    sim::TreatyKind treaty = sim::TreatyKind::none;
    std::uint32_t line = 0;
};

struct Variable {
    std::string id{};
    bool counter = false;  // else a flag
    std::int64_t min = 0, max = 1, start = 0;
    std::uint32_t line = 0;
};
struct Goal {
    std::string id{};
    bool required = true;
    bool hidden = false;
    std::string text{};  // empty: the game writes the sentence (sentences.hpp)
    Condition when{};
    Number hold_turns = same_number(1);
    Number until_turn{};
    Number points{};
    std::vector<Effect> then{};
    std::uint32_t line = 0;
};
struct Failure {
    std::string id{};
    std::string text{};
    Condition when{};
    Number hold_turns = same_number(1);
    std::uint32_t line = 0;
};
struct Trigger {
    std::string id{};
    Condition when{};
    Number repeat_every{};
    std::vector<Effect> then{};
    std::uint32_t line = 0;
};
// The first link whose `on` fits the result is taken; an empty `on` always fits.
struct Link {
    std::string on{};
    std::string to{};
    std::uint32_t line = 0;
};
// Race, banner and personality of a computer player: -1 = drawn from the seed. The human's are in Campaign.
struct Empire {
    std::string id{};
    bool human = false;
    int race = -1;
    int banner = -1;
    int personality = -1;
    std::string ruler{};  // text key; empty = one of the race's names from the player's data
    std::uint32_t line = 0;
};
// A ship the orders of the map may create. `parts.name` stays empty here: the name is a text of the campaign.
struct Design {
    std::string id{};
    std::string name{};  // text key; empty = the game's own name of the class
    sim::CampaignDesign parts{};
    std::uint32_t line = 0;
};
struct Place {
    std::string id{};
    int star = -1;
    std::string name{};  // text key, may be empty
    std::uint32_t line = 0;
};

// A map from the galaxy generator with what is to be done on it.
struct Map {
    std::optional<std::uint32_t> seed{};  // none = another galaxy in every run
    int size = 0;                         // 0 small .. 3 huge
    int age = 1;                          // 0 mineral rich, 1 average, 2 organic rich
    int tech_level = 1;                   // 0 pre-warp, 1 average, 2 advanced
    std::string fingerprint{};            // of the galaxy the author saw (has_fingerprint), may be empty
    bool tactical_combat = true;
    bool random_events = true;
    bool invaders = true;
    std::vector<Empire> empires{};  // the human is one of them
    std::vector<Place> places{};
    std::vector<Design> designs{};
    std::vector<Effect> at_start{};
    std::vector<std::string> briefing{};  // text keys, one per page
    std::vector<Goal> goals{};
    std::vector<Failure> failures{};
    std::vector<Trigger> triggers{};
    bool usual_victory_wins = false;
    Number gold_turns{}, silver_turns{};  // 0 = no such medal
    std::vector<Link> links{};
};
struct Ending {
    bool victory = true;
    Number points{};
    std::vector<std::string> epilogue{};  // text keys, one per page
};
enum class StationKind : std::uint8_t { map, ending };
struct Station {
    std::string id{};
    StationKind kind = StationKind::map;
    std::string title{};  // text key
    Map map{};            // StationKind::map
    Ending ending{};      // StationKind::ending
    std::uint32_t line = 0;
};

struct Author {
    std::string name{};
    std::string role{};
};

// When the player may save: never = the campaign leaves no trace (no save, no score), as the tutorial (S78).
enum class Saving : std::uint8_t { any_time, never };

struct Campaign {
    std::string id{}, version{}, licence{};
    std::string title{}, summary{};  // text keys
    std::vector<Author> authors{};
    std::vector<std::string> languages{};
    std::string default_language{};
    std::string start{};
    Saving saving = Saving::any_time;
    int race = 0;
    int banner = 0;
    bool ask_ruler = false;
    std::string ruler{};  // text key; empty and not asked = a name of the race from the player's data
    std::array<int, kLevels> game_levels{1, 2, 3};
    bool level_changes = true;                // between two maps
    std::vector<std::string> rule_options{};  // the preset as it is today; for a map: options_for()
    bool recommended_rules = true;            // the preset of the file, else "none"
    std::vector<std::string> options_on{};    // what the file names itself on top of the preset
    std::vector<std::string> options_off{};   // and what it takes away
    std::vector<Variable> variables{};
    std::vector<Station> stations{};

    [[nodiscard]] const Station* station(std::string_view id) const noexcept;
};

// ---- reading ----

// One mistake (or a warning) in the files.
struct Problem {
    bool warning = false;
    std::string file{};
    std::uint32_t line = 0;  // 0 = the whole file
    std::string station{};
    std::string text{};
    // "campaign.json, line 12, station first: ..."
    [[nodiscard]] std::string sentence() const;
};
struct ReadResult {
    std::optional<Campaign> campaign{};  // empty when there is a mistake
    std::vector<Problem> problems{};
};
// Reads and checks campaign.json. The texts are checked separately (texts.hpp).
[[nodiscard]] ReadResult read_campaign(std::string_view json, std::string_view file = "campaign.json");

// All text keys the campaign uses, each once, with the line of the first use.
struct TextUse {
    std::string key{};
    std::uint32_t line = 0;
    std::string station{};
};
[[nodiscard]] std::vector<TextUse> used_texts(const Campaign& campaign);

// ---- for the simulation ----

// Number of an empire in the game: the human is 0, the others follow in the order of the file; -1 = no such id.
[[nodiscard]] int empire_number(const Map& map, std::string_view id) noexcept;
[[nodiscard]] int place_star(const Map& map, std::string_view id) noexcept;
// The ship groups of the map in the order in which the file creates them; a group's number is its place here.
[[nodiscard]] std::vector<std::string> ship_groups(const Map& map);
// The first effect that makes the group, null = none does.
[[nodiscard]] const Effect* group_maker(const Map& map, std::string_view group) noexcept;
// The rules of a map with all ids and levels resolved. The names of the designs are left to the caller (texts).
[[nodiscard]] sim::Mission make_mission(const Campaign& campaign, const Map& map, Level level);
// The places that lie outside a galaxy of so many stars, as one sentence; empty = all fit.
[[nodiscard]] std::string check_places(const Map& map, int stars);
// The rule options of a map. One with a fixed seed is the galaxy its author saw: "recommended" then has the repairs of
// the galaxy generator that format 1.0 names, not those that a later program recommends (#1029).
[[nodiscard]] std::vector<std::string> options_for(const Campaign& campaign, const Map& map);
// Those repairs. A new one is no part of them: a map that wants it names it in "options".
[[nodiscard]] std::span<const std::string_view> generator_repairs() noexcept;
// Whether the option changes what the generator makes from a seed.
[[nodiscard]] bool changes_galaxy(std::string_view option);
// The fingerprint of a galaxy: "2-" and SHA-256 over the stars (place, class, size, wormhole, nebula) and their
// planets. The first kind, before 2026-12-25, has no "2-" and says nothing about wormholes and nebulae.
enum class FingerprintKind : std::uint8_t { first, second };
[[nodiscard]] std::string map_fingerprint(const sim::TurnState& game, FingerprintKind kind = FingerprintKind::second);
// Whether the galaxy is the one of a fingerprint in a file, of either kind.
[[nodiscard]] bool has_fingerprint(const sim::TurnState& game, std::string_view fingerprint);
[[nodiscard]] bool is_fingerprint(std::string_view text) noexcept;

}  // namespace openmoo2::campaign
