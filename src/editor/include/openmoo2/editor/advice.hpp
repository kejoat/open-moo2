// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the guide of the campaign editor knows for its author (docs/design/campaign-editor-steps.md section 1, #1638):
// numbers that fit the galaxy, a judgement of the galaxy, the texts as long as he writes none, the goals as sentences
// with fields, and what is certain to go wrong, with a repair. Pure functions on the plan and the galaxy.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/editor/galaxy_facts.hpp"
#include "openmoo2/editor/plan.hpp"

namespace openmoo2::editor {

// Without the blanks at both ends.
[[nodiscard]] std::string trimmed(std::string_view text);
// Whether the player and this opponent (its place in the plan) can have a treaty at all.
[[nodiscard]] bool can_sign(const GalaxyFacts& galaxy, std::size_t rival) noexcept;

// ---- numbers that fit ----
// A new task of a card with numbers from this galaxy; `rival` and the star are chosen, too. Empty = not possible here
// (no free star to settle, nobody who signs a treaty).
[[nodiscard]] std::optional<Task> new_task(Card card, const Plan& plan, const GalaxyFacts& galaxy, bool german);
// `to` as it is after a change from `from`: numbers the author has not touched become those that fit now, on another
// galaxy the places move to stars that can be settled, and goals about an opponent that is gone go with it.
[[nodiscard]] Plan fitted(const Plan& from, Plan to, const GalaxyFacts& before, const GalaxyFacts& now);

// ---- words ----
// What the author reads about the galaxy: how far, how much room, what that is good for.
[[nodiscard]] std::string galaxy_words(const GalaxyFacts& galaxy, bool german);
// What there is at a star: how far, how many good planets, whose home, a guard.
// `changed_later`: effects at the start of the map change planets, and the number is the one before (#2727).
[[nodiscard]] std::string star_words(const GalaxyFacts& galaxy, int star, bool german, bool changed_later = false);
// Whether a new campaign may begin with it: neither tight nor empty.
[[nodiscard]] bool fair_galaxy(const GalaxyFacts& galaxy);
// The texts the program writes from the plan, in the language of the campaign.
[[nodiscard]] std::string own_title(std::string_view language);
// A name for a star that is none of `taken`.
[[nodiscard]] std::string own_place_name(bool german, const std::set<std::string>& taken);
[[nodiscard]] std::string own_begin(const Plan& plan);
[[nodiscard]] std::string own_end(const Plan& plan);
// Whether the words of an ending are the program's: every paragraph is one own_end() has for some goal, whichever goals
// there were when it was written.
[[nodiscard]] bool is_own_end(std::string_view words, bool german);

// A goal as a sentence with fields. The order of the fields is that of the language.
enum class FieldKind : std::uint8_t { none, must, count, hold, until, star, rival, treaty };
struct Piece {
    std::string text{};
    FieldKind field = FieldKind::none;  // none = plain words between the fields
    friend bool operator==(const Piece&, const Piece&) = default;
};
// `rivals` = the names of the opponents, in the order of the plan.
[[nodiscard]] std::vector<Piece> sentence_of(const Task& task, const Plan& plan, const std::vector<std::string>& rivals,
                                             bool german);
// The next or the one before of a field's values; a number moves by one step, or by ten.
[[nodiscard]] Task stepped(const Task& task, FieldKind field, int by, bool large, const Plan& plan);
// The number of a field and its limits; empty = the field is no number.
struct NumberField {
    int value = 0, least = 0, most = 0;
};
[[nodiscard]] std::optional<NumberField> number_of(const Task& task, FieldKind field);
[[nodiscard]] Task with_number(Task task, FieldKind field, int value);

// ---- what is certain ----
struct Advice {
    enum class Kind : std::uint8_t {
        fine,
        look,  // the map starts, but this cannot come true
        stop,  // the map cannot start
    };
    enum class About : std::uint8_t {
        nothing,
        title,      // the campaign has no name
        victory,    // nobody can win the map
        star_name,  // of the star of `task`
        star,       // which one it is
        goal,       // what `task` asks for
    };
    Kind kind = Kind::fine;
    Words text{};
    std::optional<Plan> repaired{};  // with it a button that does it
    Words button{};
    std::string task{};  // the goal it is about
    About about = About::nothing;
    FieldKind field = FieldKind::none;  // of that goal, when one of its values is wrong
};
// Everything that is certain to go wrong, in the order of the plan; each repair is one for the plan as it is now.
[[nodiscard]] std::vector<Advice> all_advice(const Plan& plan, const GalaxyFacts& galaxy);
// The worst of it: what stops the map comes first. `fine` when there is nothing.
[[nodiscard]] Advice advice_for(const Plan& plan, const GalaxyFacts& galaxy);

}  // namespace openmoo2::editor
