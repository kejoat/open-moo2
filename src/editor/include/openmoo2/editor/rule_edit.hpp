// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What can be done with the goals and events of a map (rules.hpp, #2100). Each of these gives the commands of one step
// to undo, or says why it is not possible. A step works on a copy of the map and hands over only what differs; what
// nobody names any more afterwards (a text, a place, a ready-made ship, something to remember) goes with it, as long as
// nothing else speaks of it.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/galaxy_facts.hpp"
#include "openmoo2/editor/rules.hpp"
#include "openmoo2/editor/storage.hpp"

namespace openmoo2::editor {

struct RuleChange {
    std::vector<Command> commands{};
    Path chosen{};         // the part to look at afterwards, from the map on
    std::string member{};  // and its field, "" = none
};
using RuleResult = Expected<RuleChange, Words>;

// Ready-made events: a condition and what happens then.
enum class EventCard : std::uint8_t { message, help, attack, new_goal, money, knowledge, war, end };
inline constexpr std::size_t kEventCards = 8;

inline constexpr std::size_t kMostRuleGoals = 12, kMostRuleDefeats = 12, kMostRuleEvents = 200;

class RuleEdit {
public:
    // `galaxy` may be null: then only the places there are can be named.
    RuleEdit(const Document& document, std::string_view station, const GalaxyFacts* galaxy);

    // ---- whole ones; they come last in their list ----
    [[nodiscard]] RuleResult add_goal(const Form& condition) const;
    [[nodiscard]] RuleResult add_defeat(const Form& condition) const;
    [[nodiscard]] RuleResult add_event(const Form& effect) const;
    [[nodiscard]] RuleResult add_event(EventCard card) const;
    [[nodiscard]] RuleResult add_at_start(const Form& effect) const;

    // ---- their lines ----
    // Behind the condition `beside`, in its group; the only one of a rule becomes a group with it.
    [[nodiscard]] RuleResult add_condition(const Path& beside, const Form& form) const;
    // Behind the effect `beside`, or as the last of the rule at `beside`.
    [[nodiscard]] RuleResult add_effect(const Path& beside, const Form& form) const;
    // Takes out a rule, a condition or an effect. The last condition or effect of an event takes the event along.
    [[nodiscard]] RuleResult remove(const Path& outer) const;
    [[nodiscard]] RuleResult clear_start() const;  // everything that is there at the start
    [[nodiscard]] RuleResult move(const Path& outer, int by) const;
    [[nodiscard]] RuleResult turn_round(const Path& outer) const;  // "not", or no longer
    [[nodiscard]] RuleResult group(const Path& outer) const;       // the condition stands in a group of its own

    // ---- their fields ----
    [[nodiscard]] RuleResult add_field(const Path& part, const Slot& slot, std::string_view words = {}) const;
    [[nodiscard]] RuleResult remove_field(const Path& part, const Slot& slot) const;
    [[nodiscard]] RuleResult set_number(const Path& part, const Slot& slot, std::optional<std::size_t> level,
                                        std::int64_t value) const;
    [[nodiscard]] RuleResult set_levels(const Path& part, const Slot& slot, bool each) const;
    [[nodiscard]] RuleResult set_share(const Path& part, const Slot& slot, bool share) const;
    [[nodiscard]] RuleResult choose(const Path& part, const Slot& slot, const RuleChoice& choice) const;
    // The place at this star, a new one when it has none.
    [[nodiscard]] RuleResult set_star(const Path& part, const Slot& slot, int star) const;

    // The list a new empire, place ... is taken from would be empty; "" = it can be used now.
    [[nodiscard]] Words why_not(const Form& form) const;

private:
    class Draft;
    const Document& document_;
    std::string station_;
    const GalaxyFacts* galaxy_;
};

// What makes `from` say what `to` says, as few commands as a person would need; `at` = where it stands.
void changes_between(const JsonValue& from, const JsonValue& to, const Path& at, std::vector<Command>& out);

}  // namespace openmoo2::editor
