// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The run through a campaign: a small record and pure functions on it (docs/design/campaign.md section 3). Moving on
// depends on the run, the campaign and what happened on the map only; nothing is drawn by lot. The lines of a save
// (sections CAMP and MISN) are written and read here.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/campaign_marks.hpp"

namespace openmoo2::campaign {

enum class Medal : std::uint8_t { none, bronze, silver, gold };
[[nodiscard]] std::string_view to_string(Medal medal) noexcept;

// What a map ended with.
struct MapResult {
    std::string station{};
    std::string result{};  // "won", "lost" or a name of the author
    std::int64_t turns = 0;
    std::int64_t attempts = 1;
    std::int64_t points = 0;
    Medal medal = Medal::none;
    Level level = Level::normal;
    friend bool operator==(const MapResult&, const MapResult&) = default;
};

// What the page after a map and the card tell of it beside the result (card.hpp, #2929). Nothing of it is judged.
enum class Figure : std::uint8_t {
    goals,        // reached
    goals_of,     // of so many that were shown
    battles_won,  // the battles and ships as the record of the empire has them
    battles_lost,
    battles_drawn,
    ships_built,
    ships_lost,
    ships_destroyed,
    colonies,  // these three at the end
    people,
    technologies,
    failed_turns,  // of the attempts before the one that counts
    seconds,       // playing time, those attempts included
};
inline constexpr std::size_t kFigures = 13;
inline constexpr std::int64_t kNotKnown = -1;  // nobody noted it (an older program): a dash, never 0
inline constexpr std::int64_t kHighestFigure = 1'000'000'000;
struct MapNumbers {
    std::array<std::int64_t, kFigures> figures{kNotKnown, kNotKnown, kNotKnown, kNotKnown, kNotKnown,
                                               kNotKnown, kNotKnown, kNotKnown, kNotKnown, kNotKnown,
                                               kNotKnown, kNotKnown, kNotKnown};
    std::optional<std::array<std::uint32_t, sim::kLeaderWords>> leaders{};  // a bit for each who served at the end
    [[nodiscard]] std::int64_t at(Figure f) const noexcept { return figures.at(static_cast<std::size_t>(f)); }
    void set(Figure f, std::int64_t n) noexcept {
        figures.at(static_cast<std::size_t>(f)) = n < 0 ? kNotKnown : n > kHighestFigure ? kHighestFigure : n;
    }
    [[nodiscard]] bool known() const noexcept { return *this != MapNumbers{}; }
    friend bool operator==(const MapNumbers&, const MapNumbers&) = default;
};
// What the failed attempts at the map the run stands at have taken.
struct Tried {
    std::int64_t turns = 0;
    std::int64_t seconds = 0;  // kNotKnown = nobody has measured them
    friend bool operator==(const Tried&, const Tried&) = default;
};

// What the player took at a fork.
struct Decision {
    std::string station{};
    std::string option{};
    friend bool operator==(const Decision&, const Decision&) = default;
};

struct Run {
    std::string campaign{}, version{}, sha256{};  // of the package the run was started with
    std::uint32_t seed = 0;
    std::uint32_t again = 0;  // begun again from a station of another run: its number, 0 = from the beginning (#2103)
    Level level = Level::normal;
    std::string station{};                  // where the player is
    std::int64_t attempts = 1;              // at this map
    std::vector<std::int64_t> variables{};  // one per variable, as they were when the station was entered
    std::vector<MapResult> results{};       // the maps behind the player, in their order
    Choices choices{};                      // the answers at the start; none in a campaign that asks nothing
    std::vector<Decision> decisions{};      // at the forks behind the player, in their order
    Bag bag{};                              // what can come along into this map or a later one (bag.hpp)
    std::string file_sha256{};  // of the one file the campaign was started from (#465); empty = from a folder
    // For the card alone (#2929): one for each result, or none at all; and the attempts before this one, none = there
    // were none or nobody knows. They stand in parts of their own in a save and in the file of a run (card_lines).
    std::vector<MapNumbers> numbers{};
    std::optional<Tried> tried{};
    friend bool operator==(const Run&, const Run&) = default;
};

[[nodiscard]] Run start_run(const Package& package, Level level, std::uint32_t seed);
// The same with the player's answers, for a campaign that asks for some: a chosen level of the game decides the level,
// and what was left to the lot is drawn from the seed. The run stands at the station the answers lead to.
[[nodiscard]] Run start_run(const Package& package, Level level, std::uint32_t seed, Choices choices);
// The seed of the galaxy of a map: the author's, else one made from the run's seed and the station's id.
[[nodiscard]] std::uint32_t map_seed(const Run& run, const Station& station) noexcept;

// The state a map is started with, from the variables of the run.
[[nodiscard]] sim::MissionState start_map(const Run& run, const sim::Mission& mission);

// ---- between two maps ----

// Whether all conditions of a way, a page or an option are true now (none = yes). `variables` as in Run.
[[nodiscard]] bool holds(const Campaign& campaign, const std::vector<Condition>& when,
                         const std::vector<std::int64_t>& variables, Level level);
// Whether a flag or a counter decides about one of them, so that nobody knows the answer before the story is there.
[[nodiscard]] bool asks_story(const std::vector<Condition>& when);
// What of a list (pages, steps, lines of a talk) is to be shown now.
template <class T>
[[nodiscard]] std::vector<T> shown_now(const Campaign& campaign, const std::vector<T>& list,
                                       const std::vector<std::int64_t>& variables, Level level) {
    std::vector<T> out;
    for (const T& e : list) {
        if (holds(campaign, e.when, variables, level)) {
            out.push_back(e);
        }
    }
    return out;
}
// The same at the station the run stands at.
template <class T>
[[nodiscard]] std::vector<T> pages_now(const Campaign& campaign, const Run& run, const std::vector<T>& pages) {
    return shown_now(campaign, pages, run.variables, run.level);
}
// Where the result of a map leads: the station of the first link that fits; empty = the player tries again. A link
// without "on" fits every result but a defeat. `variables` = as the map left them. A sequence has the result "".
[[nodiscard]] std::string next_station(const Campaign& campaign, const Station& station, std::string_view result,
                                       const std::vector<std::int64_t>& variables, Level level);
// The run after the sequence it stands at was told: what it changes comes first, then its links are looked at.
[[nodiscard]] Run after_sequence(const Campaign& campaign, const Run& run);
// Also for earlier runs whose officers were tied to ships on another branch.
void release_officers(const Campaign& campaign, Run& run);
// The run after an option of the fork it stands at was taken; the run as it is when that option is closed or not there.
[[nodiscard]] Run after_fork(const Campaign& campaign, const Run& run, std::size_t option);
// The run after an answer of a scene that a sequence shows: its flags and counters; as it is when the answer is closed.
[[nodiscard]] Run after_answer(const Campaign& campaign, const Run& run, const SceneAnswer& answer);
// The points and the medal of a map that ended after `turns` turns. Without a victory only the points of its goals.
// Whoever has played on after the victory (MissionState::won_turn) loses nothing by it.
[[nodiscard]] MapResult judge_map(const Run& run, const Station& station, const sim::Mission& mission,
                                  const sim::MissionState& state, std::int64_t turns);
// The run after the map: at the next station with the variables as they are now, or at the same map with one attempt
// more and the variables and the bag it was entered with. `bag` = what is in the bag now (bag_after); empty in a
// campaign that takes nothing along. `numbers` = what the card tells of this attempt alone.
[[nodiscard]] Run after_map(const Campaign& campaign, const Run& run, const Station& station,
                            const sim::MissionState& state, const MapResult& result, Bag bag = {},
                            MapNumbers numbers = {});

// The sum of the run at an ending: the points of the maps and of the ending, then 80, 100 or 130 % by the lowest level
// that was played.
struct Score {
    std::int64_t maps = 0;
    std::int64_t ending = 0;
    std::int64_t percent = 100;
    std::int64_t total = 0;
    std::int64_t turns = 0;
};
[[nodiscard]] Score score_of(const Run& run, const Ending& ending);

// ---- lines of the save ----
[[nodiscard]] std::vector<std::string> run_lines(const Run& run);
[[nodiscard]] Expected<Run, std::string> parse_run(std::span<const std::string> lines);
[[nodiscard]] std::vector<std::string> mission_lines(const sim::MissionState& state);
[[nodiscard]] Expected<sim::MissionState, std::string> parse_mission(std::span<const std::string> lines);
// The marks of the ships and treaties (sim/campaign_marks.hpp), further lines of the same section: parse_mission passes
// over them. A ship of a group the map does not have is an error.
struct MapMarks {
    std::vector<std::uint32_t> ships{};
    std::vector<std::uint32_t> players{};
    friend bool operator==(const MapMarks&, const MapMarks&) = default;
};
[[nodiscard]] std::vector<std::string> mark_lines(const MapMarks& marks);
[[nodiscard]] Expected<MapMarks, std::string> parse_marks(std::span<const std::string> lines, int groups);
// The step the guide of the map is at, one more line of the section, and passed over in the same way; without the line
// it is 0. As many as `steps` are done at most.
[[nodiscard]] std::string guide_line(int step);
[[nodiscard]] Expected<int, std::string> parse_guide_step(std::span<const std::string> lines, std::size_t steps);
// The variables as the briefing of the map was told with them (MissionState::briefed), for a section of their own
// (`brif`), which a program that does not know it keeps and passes over (#2365). The first line names the map: one that
// such a program has kept may be of an earlier one. Lines of another map, or that are none, give nothing.
[[nodiscard]] std::vector<std::string> briefing_lines(const Run& run, const sim::MissionState& state);
[[nodiscard]] std::vector<std::int64_t> parse_briefing(std::span<const std::string> lines, const Run& run);
// The confirmed selection for this attempt. Just the map line means the player chose nobody.
[[nodiscard]] std::vector<std::string> pick_lines(const Run& run, const Bag& along);

// What came later (#2702, #2703), in a section of its own (`camx`), which a program that does not know it keeps and
// passes over: who was hired on this map, and the messages of its start in their order while
// its first turn stands.
struct MapMore {
    std::array<std::uint32_t, sim::kLeaderWords> hired{};
    std::optional<std::vector<sim::MissionNews>> opening{};  // none = the save does not say; empty = there were none
};
[[nodiscard]] std::vector<std::string> more_lines(const Run& run, const std::vector<std::uint32_t>& players,
                                                  const std::vector<sim::MissionNews>* opening);
// The first line names the map, as above. A line that is none of these takes all of them out.
[[nodiscard]] MapMore parse_more(std::span<const std::string> lines, const Run& run);
// The places of the ships that came along (#2885), ascending; `ships` = their marks. In a section of its own again
// (`came`): a program that knows `camx` and not this keeps both.
[[nodiscard]] std::vector<std::string> came_lines(const Run& run, const std::vector<std::uint32_t>& ships);
[[nodiscard]] std::vector<int> parse_came(std::span<const std::string> lines, const Run& run);
// The date with which the map begins to be shown (Map::date), for the list of the saved games, which does not read the
// campaign's files; only where it is not the usual one, and passed over by parse_mission.
[[nodiscard]] std::string date_line(int date);
[[nodiscard]] int parse_date(std::span<const std::string> lines);

}  // namespace openmoo2::campaign
