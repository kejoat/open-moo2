// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What is to be done on a map and what happens there, as sentences with fields (docs/design/campaign-editor-steps.md
// section 3.14, #2100): its goals, what loses it, its events, and what is there at the start. All of it is read out of
// the document and never kept beside it. What this program cannot show is a line of its own that is marked as made by
// hand; it stays word for word.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/rule_forms.hpp"

namespace openmoo2::editor {

enum class RuleKind : std::uint8_t { goal, defeat, event, start };
// One of them: its place in its list. There is one `start` at most.
struct RuleRef {
    RuleKind kind = RuleKind::goal;
    std::size_t number = 0;
    friend bool operator==(const RuleRef&, const RuleRef&) = default;
};

// Names the editor itself does not know: of the player's data and of the galaxy. One that is not set, or gives "",
// makes the number or the id appear.
struct RuleNames {
    std::function<std::string(std::string_view empire)> empire{};
    std::function<std::string(int race)> race{};  // for whoever makes `empire` himself, of several maps
    std::function<std::string(SlotKind kind, int number)> data{};  // a technology, a building, a leader
    std::function<std::string(int hull)> hull{};                   // of a class of warships
    std::function<std::string(int star)> star{};
    std::string money = "BC";
};

// Words of a sentence, or one of its fields.
struct RulePiece {
    std::string text{};
    const Slot* slot = nullptr;  // null = plain words
    bool missing = false;        // nothing fits: the value is not there, or names something that is not
};
enum class LineKind : std::uint8_t {
    head,       // plain words over what follows
    condition,  // of the map
    group,      // "one of these:" over several conditions
    effect,
    extras,  // what else belongs to the whole
    by_hand,
};
struct RuleLine {
    LineKind kind = LineKind::head;
    Path part{};   // of the object with the fields, from the map on ("goals", 0, "when")
    Path outer{};  // the same with the "not" round it; what is taken out, moved and joined
    int depth = 0;
    bool negated = false;
    std::vector<RulePiece> pieces{};
    [[nodiscard]] bool chosen_by(const Path& path) const noexcept { return part == path || outer == path; }
};

struct Rule {
    RuleRef ref{};
    std::string id{};
    Path at{};
    std::vector<RuleLine> lines{};
    bool must = true, hidden = false;  // a goal
    int turn = 0;                      // an event: the turn it waits for, 0 = none
    Path turn_at{};                    // the condition that says so; empty = its turn cannot be moved
    int until = 0;                     // a goal: its last turn
    bool repeats = false;
    bool by_hand = false;               // it has parts this program cannot show
    bool simple = true;                 // the simple view can change all of it
    std::vector<std::string> places{};  // the ids of those it speaks of, each once
    std::string short_words{};          // for a list
};

// The slots of the words that join conditions; they are no members of the file.
[[nodiscard]] const Slot& join_slot();   // "and", "or", in front of a condition
[[nodiscard]] const Slot& group_slot();  // "all of these", "one of these", "at least so many of these"
[[nodiscard]] const Slot& some_slot();   // how many of these

// The rules of a map in the order goals, defeats, events, start. Empty = there is no such map.
[[nodiscard]] std::vector<Rule> read_rules(const Document& document, std::string_view station, const RuleNames& names,
                                           bool german);
// The rule and the part of it a path of the whole document means, for a mistake; false = none of this map.
[[nodiscard]] bool rule_at(const std::vector<Rule>& rules, const Path& in_map, RuleRef& rule, std::size_t& line);
// Who can put a mistake at this place right: the field of `member` on its line ("" = the line as a whole), or, because
// no sentence shows it, only the file.
struct RulePlace {
    bool by_hand = false;
    std::string member{};
};
[[nodiscard]] RulePlace place_in_rules(const std::vector<Rule>& rules, const Path& in_map);

// ---- what a field shows ----

// A place as the author calls it: its name, else that of its star.
[[nodiscard]] std::string place_words(const Document& document, std::string_view station, std::string_view place,
                                      const RuleNames& names);
// Where a field of this part stands: in the part itself, or in the count it names; null = there is none.
[[nodiscard]] const JsonValue* part_of(const Document& document, const JsonValue& part, const Slot& slot);
// The way to that count in the document; empty = there is none.
[[nodiscard]] Path count_path(const Document& document, const JsonValue& part);
// The number of a field: the same on all levels, or one for each.
struct RuleNumber {
    std::array<std::int64_t, 3> values{};  // easy, normal, hard
    bool levels = false;                   // one for each
    bool share = false;                    // per cent of what there was at the start
    bool there = false;                    // it stands in the file; else the values are those that count without it
};
// `share`: the member "of_start" may stand in its place.
[[nodiscard]] RuleNumber number_in(const JsonValue& part, const Slot& slot);
// The member a field stands in: its own, but for SlotKind::past the one of "event", "goal" and "scene" that is there.
[[nodiscard]] std::string_view member_in(const JsonValue& part, const Slot& slot) noexcept;

// What can be taken in a field with a list. `value` is what stands in the file.
struct RuleChoice {
    JsonValue value{};
    std::string words{};
    bool on = false;
    int fresh = -1;             // it does not exist yet: a new name, or the number of a ready ship
    std::string_view member{};  // SlotKind::past: where it stands, "event", "goal" or "scene"
};
[[nodiscard]] std::vector<RuleChoice> choices_for(const Document& document, std::string_view station, const Path& part,
                                                  const Slot& slot, const RuleNames& names, bool german);

}  // namespace openmoo2::editor
