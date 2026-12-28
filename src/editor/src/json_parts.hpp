// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Looking into the trees of a campaign and making new parts of them, for the editor's own files.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/json.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor::parts {

inline constexpr std::string_view kMain = "campaign.json", kStations = "nodes";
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

}  // namespace openmoo2::editor::parts
