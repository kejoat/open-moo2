// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Looking into the trees of a campaign and making new parts of them, for the editor's own files.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/json.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor::parts {

inline constexpr std::string_view kMain = "campaign.json", kStations = "nodes";
inline constexpr std::array<std::string_view, 3> kComesAlong{"money", "technologies", "leaders"};  // in "bring"
inline constexpr std::size_t kNoIndex = static_cast<std::size_t>(-1);

// ---- making ----
using Member = std::pair<std::string_view, JsonValue>;
inline JsonValue object_of(std::vector<Member> members) {
    JsonValue out;
    out.type = JsonValue::Type::object;
    for (Member& m : members) {
        out.members.push_back({std::string{m.first}, std::move(m.second)});
    }
    return out;
}
inline JsonValue list_of(std::vector<JsonValue> items = {}) {
    JsonValue out;
    out.type = JsonValue::Type::array;
    out.items = std::move(items);
    return out;
}

// ---- looking ----
inline std::string text_in(const JsonValue& v, std::string_view name) {
    const JsonValue* m = v.find(name);
    return m != nullptr && m->is_string() ? m->string : std::string{};
}
inline std::optional<std::int64_t> whole_in(const JsonValue& v, std::string_view name) {
    const JsonValue* m = v.find(name);
    return m != nullptr && m->is_integer() ? std::optional{m->integer} : std::nullopt;
}
inline const std::vector<JsonValue>& list_in(const JsonValue& v, std::string_view name) {
    static const std::vector<JsonValue> kNothing;
    const JsonValue* m = v.find(name);
    return m != nullptr && m->is_array() ? m->items : kNothing;
}
// Whether the value has no other members than these.
inline bool only(const JsonValue& v, std::initializer_list<std::string_view> known) {
    return v.is_object() && std::ranges::all_of(v.members, [&](const JsonMember& m) {
               return std::ranges::find(known, m.key) != known.end();
           });
}
// The item of a list with this id.
inline std::size_t index_of(const std::vector<JsonValue>& list, std::string_view id) {
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (text_in(list[i], "id") == id) {
            return i;
        }
    }
    return kNoIndex;
}

// ---- scenes ----
// The scenes a station shows, as scenes_of() of the game's check counts them: a map those of its briefing and its
// effects, a sequence those of its steps, and those a talk in them leads on to. A condition ("after") shows none.
inline std::set<std::string> scenes_shown(const JsonValue& station, const std::vector<JsonValue>& scenes) {
    std::set<std::string> shown;
    const auto effects = [&](const JsonValue& part, std::string_view list) {
        for (const JsonValue& e : list_in(part, list)) {
            if (text_in(e, "do") == "scene") {
                shown.insert(text_in(e, "scene"));
            }
        }
    };
    if (const JsonValue* briefing = station.find("briefing")) {
        shown.insert(text_in(*briefing, "scene"));
    }
    for (const JsonValue& step : list_in(station, "steps")) {
        shown.insert(text_in(step, "scene"));
    }
    effects(station, "at_start");
    for (const std::string_view list : {"goals", "triggers"}) {
        for (const JsonValue& v : list_in(station, list)) {
            effects(v, "then");
        }
    }
    for (std::size_t seen = 0; seen != shown.size();) {
        seen = shown.size();
        for (const JsonValue& s : scenes) {
            if (!shown.contains(text_in(s, "id"))) {
                continue;
            }
            for (const JsonValue& answer : list_in(s, "answers")) {
                shown.insert(text_in(answer, "to"));
                effects(answer, "then");
            }
        }
    }
    return shown;
}

// The scenes that may speak of a part of the map at `node` (`map` = that station, as it is or will be): all but those
// that only other stations show. One that nobody shows counts: its author is not done with it.
inline std::vector<const JsonValue*> scenes_holding(const JsonValue& file, std::size_t node, const JsonValue& map) {
    const std::vector<JsonValue>& scenes = list_in(file, "scenes");
    const std::vector<JsonValue>& stations = list_in(file, kStations);
    const std::set<std::string> here = scenes_shown(map, scenes);
    std::set<std::string> elsewhere;
    for (std::size_t i = 0; i < stations.size(); ++i) {
        if (i != node) {
            elsewhere.merge(scenes_shown(stations[i], scenes));
        }
    }
    std::vector<const JsonValue*> out;
    for (const JsonValue& s : scenes) {
        if (const std::string id = text_in(s, "id"); here.contains(id) || !elsewhere.contains(id)) {
            out.push_back(&s);
        }
    }
    return out;
}

}  // namespace openmoo2::editor::parts
