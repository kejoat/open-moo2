// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Everything a map can ask for and do, as sentences with fields (docs/design/campaign-editor-steps.md section 3.14,
// #2100): one table with the conditions and the effects of the format, their members, their limits and their words in
// both languages. Whoever adds a part to the format adds its line here; a test finds one that is missing.
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "openmoo2/editor/storage.hpp"

namespace openmoo2::editor {

// A word in both languages that lives as long as the program.
struct Said {
    std::string_view en{}, de{};
};

// What can stand in a field.
enum class SlotKind : std::uint8_t {
    empire,
    place,   // a star of the map
    amount,  // a number, or one for each level
    whole,   // a number that is the same on all levels
    technology,
    building,
    leader,
    word,   // one of `words`
    truth,  // yes or no; `words` = the two, yes first
    flag,   // something the story remembers
    counter,
    goal,
    past,   // an event, a goal or a scene: a member of its own for each (rules.hpp, member_in)
    group,  // of ships
    design,
    scene,
    result,  // of the map
    text,    // words the player reads, in the files of texts
    note,    // words for the author alone, in campaign.json
};
struct SlotWord {
    std::string_view value{};
    Said said{};
};
// The two sides of a map: which empire a new part speaks of first, or which ones a field takes.
enum class About : std::uint8_t { player, rival };
// A field: the member of the part it stands in.
struct Slot {
    std::string_view member{};
    SlotKind kind = SlotKind::word;
    Said ask{};             // the question when it is open
    bool optional = false;  // it may be left out; `add` is then the word that offers it
    Said add{};
    bool simple = false;  // an optional one that the simple view offers, too
    std::int64_t least = 1, most = 1'000'000'000;
    std::int64_t usual = 1;         // what a new one begins with
    std::int64_t step = 1;          // of the buttons
    Said one{}, many{};             // behind the number: "system", "systems"
    bool share = false;             // "of_start" may stand in its place: per cent of what there was at the start
    std::vector<SlotWord> words{};  // SlotKind::word, truth; the first counts where the file says nothing
    bool numbered = false;          // the values of `words` stand in the file as whole numbers
    std::optional<About> only{};    // SlotKind::empire: the game takes no other side here
    bool raiders = false;           // SlotKind::empire: the invaders and the monsters can stand here, too (#2928)
    bool of_count = false;          // it belongs to the count the part names and stands there, for every map (#2927)
};

// The groups in which the parts are offered.
enum class FormGroup : std::uint8_t { time, places, empires, ships, battles, science, story };

struct Form {
    std::string_view name{};  // "is" of a condition, "do" of an effect
    FormGroup group = FormGroup::story;
    Said title{};  // in the list of what can be taken
    // The sentence: "{who} holds {count}[ at {place}]". What stands in brackets is there only with its field.
    Said sentence{};
    Said raid{};  // the sentence when a raid comes instead of the ships of an empire (#2928)
    std::vector<Slot> slots{};
    About about = About::player;
    bool simple = false;  // the simple view can change it
    [[nodiscard]] const Slot* slot(std::string_view member) const noexcept;
};

[[nodiscard]] const std::vector<Form>& condition_forms();
[[nodiscard]] const std::vector<Form>& effect_forms();
// The parts round them: what else a goal, a defeat and an event have, as slots of a sentence behind the conditions.
[[nodiscard]] const Form& goal_form();
[[nodiscard]] const Form& defeat_form();
[[nodiscard]] const Form& event_form();
// nullptr = this program does not know it.
[[nodiscard]] const Form* condition_form(std::string_view name);
[[nodiscard]] const Form* effect_form(std::string_view name);

// Ships the author need not design: a warship gets the best parts its empire knows and early guns, about as many as
// its hull holds; the other kinds are designed by the game itself (`hull` -1), those of a raid with the number
// `raider`.
struct ReadyShip {
    std::string_view id{}, kind{};
    int hull = -1;
    int guns = 0;
    Said said{};
    int raider = -1;  // the size of an invader, or which monster
};
[[nodiscard]] const std::vector<ReadyShip>& ready_ships();

inline constexpr int kMostTechnology = 211, kMostBuilding = 48, kMostLeader = 66;

}  // namespace openmoo2::editor
