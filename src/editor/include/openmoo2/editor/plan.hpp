// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A map as the guide of the editor shows it (docs/design/campaign-editor-steps.md sections 1 and 4, #1638): with the
// ending behind it, when there is one. It is only another way to look at the document: read_plan() takes it out of the
// files, change_plan() writes what differs back as one step to undo, and whatever else stands in the files stays as it
// is.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/storage.hpp"
#include "openmoo2/sim/mission.hpp"

namespace openmoo2::editor {

// What an opponent begins with: without its first ships, as in every game, or with a second colony ship and money.
enum class Strength : std::uint8_t { weak, equal, strong };
inline constexpr std::size_t kStrengths = 3;

struct Rival {
    std::string id{};
    int race = -1;  // -1 = drawn by lot
    Strength strength = Strength::equal;
    int home = -1;        // its star; only a strong one needs it, for its ships
    std::string place{};  // the id of a place of the author's at that star, "" = one of its own
    friend bool operator==(const Rival&, const Rival&) = default;
};
inline constexpr std::size_t kMostRivals = 3;

// The six cards of the page "What is there to do?".
enum class Card : std::uint8_t {
    hold,     // `count` systems, `hold` turns in a row
    settle,   // a colony at `star`
    destroy,  // the empire `rival`
    ally,     // `treaty` with `rival`
    survive,  // until turn `count`
    money,    // `count` BC
    by_hand,  // a goal somebody wrote into the file: it is shown and can be taken out, nothing else
};
inline constexpr std::size_t kCards = 6;

struct Task {
    std::string id{};
    Card card = Card::hold;
    bool must = true;
    int count = 1;
    int hold = 1;
    int until = 0;        // the last turn, 0 = no limit
    int star = -1;        // settle: where
    std::string place{};  // the id of that place
    std::string name{};   // and what the author calls it
    std::string rival{};  // the id of an opponent
    sim::TreatyKind treaty = sim::TreatyKind::alliance;
    friend bool operator==(const Task&, const Task&) = default;
};
inline constexpr std::size_t kMostTasks = 5;  // as many as the page has room for; the file may have more (rules.hpp)
inline constexpr int kMostTurns = 999, kMostMoney = 99999, kMostSystems = 72;

// A star that has a name for the campaign, whoever speaks of it but the goals above.
struct Site {
    std::string id{};
    int star = -1;
    friend bool operator==(const Site&, const Site&) = default;
};

struct Plan {
    std::string map = "map";      // the id of the station
    bool ends = true;             // a victory leads to an ending; without one `end` says nothing
    std::string language = "en";  // of the author's words
    std::string title{};
    int race = 0;  // the player's
    int size = 0;  // of the galaxy, 0 small .. 3 huge
    std::uint32_t seed = 0;
    std::string fingerprint{};
    std::vector<Rival> rivals{};
    std::vector<Task> tasks{};
    std::vector<Site> places{};  // of events and other parts the guide does not show; they move with the galaxy
    bool other_victory = false;  // the map can be won by an event, too
    std::string begin{}, end{};  // what stands in the box before the map and after the victory
    friend bool operator==(const Plan&, const Plan&) = default;
};

// A document with this plan and nothing else, without a step to undo; its map is called "map". `id` = "own.something",
// which nobody sees and which never changes. The error: why the plan makes no campaign.
[[nodiscard]] Expected<Document, Words> new_document(const Plan& plan, std::string_view id = "own.campaign");

// Only what decides about the galaxy of a plan, with a goal that makes the campaign whole: what new_document() gets
// when somebody looks at the galaxy. Its opponents have ids of their own: the player of a map may have any (#2820).
[[nodiscard]] Plan galaxy_plan(Plan plan);

// The plan of the map with this id, "" = of the only one. The error says, for its author, why the guide cannot show it:
// there is more than one map to choose from, or something the guide would lose.
[[nodiscard]] Expected<Plan, Words> read_plan(const Document& document, std::string_view station = {});
// What makes the map say what `to` says; the map is the one `to` names.
[[nodiscard]] Expected<std::vector<Command>, Words> plan_changes(const Document& document, const Plan& to);
// Makes the document say what `to` says, as one step with this name; nothing happens when it does already.
[[nodiscard]] ChangeResult change_plan(Document& document, std::string step, const Plan& to);

// Where the words of the campaign's title stand.
[[nodiscard]] Path title_path(const Document& document);
// Where campaign.json names the other texts of a map; empty = there is no such text.
[[nodiscard]] Path begin_named(const Document& document, std::string_view map);
[[nodiscard]] Path end_named(const Document& document, std::string_view map);
// The same for each page of an ending that the plan does not show, because it has several or one made by hand; empty =
// the plan shows the ending, or a victory leads to none.
[[nodiscard]] std::vector<Path> end_pages_named(const Document& document, std::string_view map);
[[nodiscard]] Path name_named(const Document& document, std::string_view place, std::string_view map);

// The id for the next thing of a kind: "rival", "rival_2" ...
[[nodiscard]] std::string free_id(std::string_view base, const std::vector<std::string>& taken);

}  // namespace openmoo2::editor
