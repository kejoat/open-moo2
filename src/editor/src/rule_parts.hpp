// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Looking into the goals and events of a map, for rules.cpp and rule_edit.cpp (#2100).
#include <cstddef>
#include <initializer_list>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "json_parts.hpp"
#include "openmoo2/editor/rules.hpp"

namespace openmoo2::editor::rule_parts {

[[nodiscard]] constexpr std::string_view list_name(RuleKind kind) noexcept {
    return kind == RuleKind::goal     ? "goals"
           : kind == RuleKind::defeat ? "failures"
           : kind == RuleKind::event  ? "triggers"
                                      : "at_start";
}

[[nodiscard]] inline Path longer(Path path, std::initializer_list<Step> more) {
    path.insert(path.end(), more.begin(), more.end());
    return path;
}

// The map with this id and its place among the stations; null = there is none.
[[nodiscard]] std::pair<std::size_t, const JsonValue*> map_of(const Document& document, std::string_view station);

// The value at a path below another one; null = there is none.
[[nodiscard]] const JsonValue* inside(const JsonValue& v, const Path& path) noexcept;
[[nodiscard]] JsonValue* inside(JsonValue& v, const Path& path) noexcept;

// The names of the ships that an effect of the map makes.
[[nodiscard]] std::set<std::string> groups_of(const JsonValue& map);

// A word of a slot as it stands in the file.
[[nodiscard]] JsonValue value_of(const Slot& slot, std::string_view word);

// Whether `who` is a word for those who send a raid (#2928): "invaders" or "monsters", and no empire of the map.
[[nodiscard]] bool sends_raid(const JsonValue& map, std::string_view who);
// Whether a ship of this "kind" can belong to `who`.
[[nodiscard]] bool ship_fits(const JsonValue& map, std::string_view kind, std::string_view who);
// A ready ship as a design of the file.
[[nodiscard]] JsonValue design_of(const ReadyShip& ship, std::string_view id);

// An "all", "any" or "some" and nothing else that this program can change; "" = it is none.
[[nodiscard]] std::string_view group_name(const JsonValue& v) noexcept;

// Whether a path lies in number `i` of this list of the map: a goal or an event never waits for itself.
[[nodiscard]] inline bool waits_in(const Path& part, std::string_view list, std::size_t i) {
    return part.size() > 1 && part[0] == Step{std::string{list}} && part[1] == Step{i};
}

// Whether the part has nothing but what its form knows, with values a field can hold. `name` = "is" or "do".
[[nodiscard]] bool fits(const JsonValue& part, const Form& form, std::string_view name);

}  // namespace openmoo2::editor::rule_parts
