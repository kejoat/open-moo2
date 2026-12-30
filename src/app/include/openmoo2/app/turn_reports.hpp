// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The reports after a turn end (docs/re/turn-reports.md, issue #225): the news of the random events as notice boxes and
// the turn summary, with the texts of the player's own data.
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// Fills `session.pending_reports` for `session.viewer` from the state a finished turn left (before the state is written
// back: the news draws from the generator like the original's screens do). Missing texts are logged, the item is left
// out. `ended`: the empires that left the game in the turn; the Remake tells every one of them, Classic only the one
// its event slot names (#1437).
void collect_turn_reports(Session& session, sim::TurnState& state, std::span<const sim::EmpireEnd> ended,
                          std::span<const sim::GoneColony> gone);

// The same in two steps, for a person at another computer (#1722): what the turn tells him as numbers, with the names
// that stand in the game, and then his windows, in the language of his data.
struct NewsNames {  // each only when the story has that value
    std::optional<std::string> subject_race{}, second_race{}, leader_of_empire{}, leader_record{}, star{};
    std::optional<std::string> colony_star{};  // the star of the colony, and the place of its planet there
    int colony_place = 0;
    friend bool operator==(const NewsNames&, const NewsNames&) = default;
};
struct NewsTold {
    sim::NewsItem item{};
    NewsNames names{};
    std::vector<std::string> ranking{};  // the races of kind sim::kRankingNews, the best first
};
struct TurnNews {
    std::optional<sim::InvaderNotice> invaders{};
    std::vector<NewsTold> items{};
};
// Draws as collect_turn_reports; changes nothing in the session.
[[nodiscard]] TurnNews gather_turn_news(Session& session, sim::TurnState& state, std::span<const sim::EmpireEnd> ended,
                                        std::span<const sim::GoneColony> gone);
// Fills `session.pending_news`, `pending_invaders` and the events for the log. `state` is the game the numbers belong
// to.
void tell_turn_news(Session& session, const sim::TurnState& state, const TurnNews& news);
// Only what the sentences say: every other number of the items goes. Which ones a story says stands in the player's
// data.
[[nodiscard]] TurnNews only_what_is_told(Session& session, TurnNews news);

// A box about a lost planet or lost spies for a person at another computer stands in `WaitingWindows::reports` as a
// line of numbers and names; the sentence is made where he sits. Any other text comes back as it is.
[[nodiscard]] std::string lost_planet_words(Session& session, const std::string& report);
// Such a line begins with this sign; and whether a text is one. No other box goes to another computer.
inline constexpr char kLostPlanetMark = '\x01';
// Behind the sign: 0 a destroyed planet, 1 one taken over, 2 a leader who died with it (`Loss`), 3 spies who left.
inline constexpr char kLeftSpies = '3';
// Characters before the names of a box about a planet: "<mark><0..2>|<digit>|". The spies' box has none, only a number.
inline constexpr std::size_t kLostPlanetHead = 5;
[[nodiscard]] bool is_lost_planet_box(std::string_view report) noexcept;
// Several humans at one computer: keeps the empires that left the game in the turn just ended, and the colonies that
// went with their star, for every human of `next` until he sits down. Nothing in Classic.
void keep_for_news(Session& session, const save::SaveFile& next, const sim::TurnState& state);

// Puts the records of the turn summary into the message queue of `next`, the save the turn ends in, and notes in the
// session whether the summary opens by itself.
// True when one of them hangs on the computer's date (Session::first_of_april): a recording takes that turn as it was.
[[nodiscard]] bool store_turn_messages(Session& session, save::SaveFile& next, const sim::TurnState& state);
// Whether the turn summary of `session.viewer` opens by itself (the records of `game` and the player's switches).
[[nodiscard]] bool summary_opens(const Session& session, const save::SaveFile& game);

// The announcement of an invader wave when one is pending (a stay otherwise).
ui::Transition next_invader_notice(Session& session);

// The archive with the stories of the events in a language of the data.
[[nodiscard]] std::string event_archive(unsigned language);

// The turn summary when it is pending (a stay otherwise): the records of the session's save; a click on a record about
// one of the viewer's colonies opens its screen.
ui::Transition next_turn_summary(Session& session);

// The rows of that window: a text for each record of the viewer, with the own names of mods, then settler_rows().
[[nodiscard]] Expected<std::vector<ui::SummaryRow>, std::string> summary_rows(Session& session,
                                                                              const sim::TurnState& state);

// The rows about the viewer's colonists on their way (#702) that follow the messages of the turn summary, in its window
// and on the information screen, in the language of those messages (#2494); none while the comfort `summary_settlers`
// is off (always in Classic). They never open the window by themselves.
[[nodiscard]] std::vector<ui::SummaryRow> settler_rows(Session& session, const sim::TurnState& state);

// The next pending report as a notice box over the map, or a stay when none is left (the caller arms the map's prompt
// again so the next one follows when the box closes).
ui::Transition next_turn_report(Session& session);

// Remake: a box for every human whose colony was taken by mind control in the turn just ended (#1269); the original
// tells him nothing. With several people it waits until he sits down.
void tell_mind_control(Session& session, const sim::TurnState& state);
// The same for his leader who died because another empire took his last colony at a star (#2192).
void tell_lost_leaders(Session& session, const sim::TurnState& state);
// The same for a planet a computer player destroyed (opt.combat.computer_destroys_planets, #1499): the summary only
// says that the colony is lost.
void tell_destroyed_planets(Session& session, const sim::TurnState& state);
// The same for spies who left because the money had run out (#2216); the original tells nobody.
void tell_left_spies(Session& session, const sim::TurnState& state);

// Text of a story with its placeholder codes filled (exposed for tests).
// What the placeholder codes of a story are replaced by; a value that is empty is one the story's kind did not set,
// and a story that needs it is not shown (docs/re/turn-reports.md section 2).
struct StoryValues {
    std::string viewer_word{};  // "your"
    std::string third_word{};   // "the"
    bool english = true;        // plural endings exist in English only
    bool subject_is_viewer = false;
    bool second_is_viewer = false;
    std::optional<std::string> subject_race;      // 0x85, 0x90
    std::optional<std::string> second_race;       // 0x8A, 0x92
    std::optional<std::string> colony;            // 0x80
    std::optional<std::string> field;             // 0x86
    std::optional<std::string> field_n1;          // 0x87 (the field numbered by the first number)
    std::optional<std::string> leader_of_empire;  // 0x88
    std::optional<std::string> leader_record;     // 0x89
    std::optional<std::string> star;              // 0x8B
    std::optional<std::string> richness;          // 0x8C (the word numbered by the first number)
    std::optional<std::string> tech1, tech2;      // 0x8D, 0x8E
    std::optional<int> n1, n2;                    // 0x81, 0x83 / 0x82, 0x84
};

// Where the names come from (the game's data); each returns nothing for a number out of range.
struct StoryNames {
    std::function<std::optional<std::string>(int)> race, leader_of_empire, colony, star, leader_record, field, tech,
        richness;
};
// The values of one story from the numbers its kind set (`base` carries the words and the language switch).
[[nodiscard]] StoryValues story_values(const sim::StoryArgs& args, int viewer, const StoryNames& names,
                                       const StoryValues& base);

// A story with its values put in.
struct ExpandedStory {
    std::string text{};
    int missing_code = 0;  // the first code whose value the kind did not set (0: none; the text is then complete)
};
[[nodiscard]] ExpandedStory expand_story(std::string_view text, const StoryValues& v);

}  // namespace openmoo2::app
