// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a campaign leaves open at its start and what the player chose (docs/design/campaign-start.md, #994).
//
// The answers are asked once and turned into a campaign without open questions: settled() writes them into the maps,
// takes away what is not for this race, and decides every condition that asks for them. Everything behind the start
// (goals, boxes, saves, later maps) works on that campaign and knows nothing of choices.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/condition.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/race_rules.hpp"

namespace openmoo2::campaign {

struct Campaign;
struct Package;
struct Run;

// The options of a new game a campaign speaks about. The names are those of the file, the save and --campaign-choices.
enum class StartOption : std::uint8_t {
    race,
    banner,
    game_level,
    size,
    age,
    players,
    tech_level,
    tactical_combat,
    random_events,
    invaders,
};
inline constexpr std::size_t kStartOptions = 10;
[[nodiscard]] std::string_view to_string(StartOption option) noexcept;
[[nodiscard]] std::optional<StartOption> parse_start_option(std::string_view name) noexcept;

inline constexpr int kOwnRace = 13;                   // the value of `race` for an own one, "own" in the file
inline constexpr int kByLot = 0;                      // the value of `players` for a number nobody is told
inline constexpr int kMostPicks = 50;                 // what an own race may cost, or give back
inline constexpr std::size_t kMaxChoiceValues = 14;   // of a list
inline constexpr std::size_t kMaxOpenRules = 200;     // ids in "open"
inline constexpr std::size_t kMaxChosenRules = 1000;  // changed by the player: more than there will ever be
using RacePicks = std::array<std::int8_t, sim::kPickBytes>;

// What the file says about one option: nothing, one value (fixed), or the values the player chooses from.
struct Open {
    std::vector<int> values{};  // in the order of the window, each once; `players` ends with kByLot when it is allowed
    int begins = 0;             // the one the window begins with
    bool drawn = false;         // `players`: by lot among the values, the player is not asked
    std::uint32_t line = 0;
    [[nodiscard]] bool said() const noexcept { return !values.empty(); }
    [[nodiscard]] bool asked() const noexcept { return values.size() > 1 && !drawn; }
    [[nodiscard]] bool allows(int value) const noexcept;
};

// A pick an own race cannot have, or one option of it. The poor home is the option -1 of its pick.
inline constexpr int kWholePick = -2;
struct ClosedPick {
    int pick = 0;
    int option = kWholePick;
    friend bool operator==(const ClosedPick&, const ClosedPick&) = default;
};
struct OwnRace {
    int picks = 10;      // what it may cost
    int give_back = 10;  // what its weak sides may give back
    std::vector<ClosedPick> closed{};
    std::vector<int> pictures{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};  // the races whose picture it may have
    std::uint32_t line = 0;
};

// "start", "choices" and what else is open, as the file says it.
struct StartRules {
    std::array<Open, kStartOptions> options{};
    OwnRace own{};
    std::array<bool, kLevels> levels{true, true, true};  // easy, normal, hard: those the list offers
    bool open_rules_all = false;                         // "open": "ask"
    std::vector<std::string> open_rules{};               // the ids the player may switch
    std::uint32_t rules_line = 0;
    [[nodiscard]] const Open& at(StartOption option) const noexcept {
        return options[static_cast<std::size_t>(option)];
    }
    [[nodiscard]] Open& at(StartOption option) noexcept { return options[static_cast<std::size_t>(option)]; }
};

// The player's answers. An option nobody was asked for has no value, so a campaign with nothing open has none at all.
struct Choices {
    std::array<int, kStartOptions> values{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    int picture = -1;                      // the race whose picture an own race has
    std::optional<RacePicks> picks{};      // of an own race; of another one only when the campaign asks for them
    std::vector<std::string> rules_on{};   // what the player switched on ...
    std::vector<std::string> rules_off{};  // ... and off, against the campaign's own rules; sorted
    [[nodiscard]] int at(StartOption option) const noexcept { return values[static_cast<std::size_t>(option)]; }
    void set(StartOption option, int value) noexcept { values[static_cast<std::size_t>(option)] = value; }
    [[nodiscard]] bool own_race() const noexcept { return at(StartOption::race) == kOwnRace; }
    friend bool operator==(const Choices&, const Choices&) = default;
};

// Whether anything is asked before the first map (the name of the ruler is not meant, nor the level).
[[nodiscard]] bool asks_anything(const Campaign& campaign) noexcept;
// Whether a condition asks for picks, so that those of a race of the game have to be known, too.
[[nodiscard]] bool asks_picks(const Campaign& campaign) noexcept;
// Whether the player may switch this rule.
[[nodiscard]] bool rule_is_open(const Campaign& campaign, std::string_view id) noexcept;
// Whether a map of the campaign has a seed of its own, so that its stars must not move.
[[nodiscard]] bool has_fixed_stars(const Campaign& campaign) noexcept;

// The answers the windows begin with.
[[nodiscard]] Choices first_choices(const Campaign& campaign);
// The value that counts: the answer, else the campaign's own; -1 = the campaign says nothing about it.
[[nodiscard]] int value_of(const Campaign& campaign, const Choices& choices, StartOption option) noexcept;
// Why the answers do not fit the campaign, as a sentence; empty = they fit.
[[nodiscard]] std::string check_choices(const Campaign& campaign, const Choices& choices);
// Why the run cannot be played with these files (as the author wrote them); empty = it can. Asked by whoever begins a
// run and by whoever loads one.
[[nodiscard]] std::string check_run(const Package& package, const Run& run);
// The ids of the stations a way from the start leads to; they live in the campaign. Whoever checks many runs of one
// campaign gathers them once.
using StationsOfStory = std::set<std::string_view>;
[[nodiscard]] StationsOfStory stations_of_story(const Campaign& campaign);
[[nodiscard]] std::string check_run(const Package& package, const Run& run, const StationsOfStory& story);
// The same before a run begins, and more: what a save would refuse, or what no window lets anybody choose, never
// begins.
[[nodiscard]] std::string check_new_run(const Package& package, const Run& run);
// The rules with the player's changes, sorted; and the changes that lead from the campaign's rules to `chosen`.
[[nodiscard]] std::vector<std::string> chosen_rules(const Campaign& campaign, const Choices& choices);
// The first map may have more or fewer than the campaign (options_for), so `before` is what the window began with.
void note_rules(std::vector<std::string> before, std::vector<std::string> chosen, Choices& choices);
// The fewest empires that can be chosen; the usual fewest when the campaign says nothing about them.
[[nodiscard]] int fewest_players(const Campaign& campaign) noexcept;

// For how many empires the first map has room, when it takes the chosen number; else the most there can be.
[[nodiscard]] int room_at_start(const Campaign& campaign, const Choices& choices, Level level);
// Draws the number of empires that was left to the lot, among those the first map has room for; the same seed gives the
// same number.
void draw_by_lot(const Campaign& campaign, Choices& choices, Level level, std::uint32_t seed);
// The level of the campaign: the one of the list, or what the chosen level of the game counts as.
[[nodiscard]] Level level_of(const Choices& choices, Level list) noexcept;
// Which options nobody is asked for have another value on another first map, so that the answers decide them.
[[nodiscard]] std::array<bool, kStartOptions> set_by_the_way(const Campaign& campaign);

// The campaign as it is played with these answers on this level: nothing in it is open any more. What a way or a page
// asks of the story (flags, counters) stays, and holds() in run.hpp decides it when it comes to it.
[[nodiscard]] Campaign settled(const Campaign& campaign, const Choices& choices, Level level);
// The same for a whole package and the answers of a run. A campaign that asks nothing and has no ways comes back as it
// is, the same object.
[[nodiscard]] std::shared_ptr<const Package> settled(const std::shared_ptr<const Package>& package, const Run& run);

// The first map a settled campaign can come to that nobody can win: a goal it needs can never come true, or nothing is
// left that wins it. Empty = there is none.
[[nodiscard]] std::string lost_map(const Campaign& settled, Level level);

// ---- the answers as text: the save ("chosen size 2") and --campaign-choices ("size=2") ----
// One line each: "<name> <value>".
[[nodiscard]] std::vector<std::string> choice_lines(const Choices& choices);
// Takes one of them over; false = there is no such answer, or it stands there twice.
[[nodiscard]] bool read_choice(std::string_view name, std::string_view value, Choices& choices);
// "race=9,size=1": what is missing is as the windows begin. The error is a sentence.
[[nodiscard]] Expected<Choices, std::string> parse_choices(const Campaign& campaign, std::string_view text,
                                                           Level level);

// ---- conditions that ask for the answers ----
enum class Truth : std::uint8_t { no, yes, unknown };
// What is known when a condition is looked at: at the start all answers, in the checks only the race, between two maps
// the flags and counters.
struct KnownAnswers {
    int race = -1;                     // kOwnRace = an own one; -1 = not known
    const Choices* choices = nullptr;  // null = not known
    const RacePicks* picks = nullptr;
    std::optional<Level> level{};
    const std::vector<std::int64_t>* variables = nullptr;  // flags and counters; only while the story is played
};
[[nodiscard]] Truth truth_of(const Campaign& campaign, const Condition& condition, const KnownAnswers& known);
// Whether all conditions of a list are true (none = yes).
[[nodiscard]] Truth truth_of(const Campaign& campaign, const std::vector<Condition>& all, const KnownAnswers& known);
// The stations a run may begin at with what is known, in the order of the file.
[[nodiscard]] std::vector<std::string> first_stations(const Campaign& campaign, const KnownAnswers& known);

}  // namespace openmoo2::campaign
