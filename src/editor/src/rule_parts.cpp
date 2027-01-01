// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "rule_parts.hpp"

#include <algorithm>
#include <variant>

#include "openmoo2/campaign/campaign.hpp"

namespace openmoo2::editor::rule_parts {

using namespace parts;

std::pair<std::size_t, const JsonValue*> map_of(const Document& document, std::string_view station) {
    const JsonValue* list = document.find({std::string{kMain}, std::string{kStations}});
    const std::size_t at = list != nullptr ? index_of(list->items, station) : kNoIndex;
    const bool map = at != kNoIndex && text_in(list->items[at], "kind") == "map";
    return {map ? at : kNoIndex, map ? &list->items[at] : nullptr};
}

const JsonValue* inside(const JsonValue& v, const Path& path) noexcept {
    const JsonValue* here = &v;
    for (const Step& step : path) {
        if (const auto* name = std::get_if<std::string>(&step)) {
            here = here->find(*name);
        } else if (const auto* at = std::get_if<std::size_t>(&step)) {
            here = here->is_array() && *at < here->items.size() ? &here->items[*at] : nullptr;
        }
        if (here == nullptr) {
            return nullptr;
        }
    }
    return here;
}
JsonValue* inside(JsonValue& v, const Path& path) noexcept {
    return const_cast<JsonValue*>(inside(std::as_const(v), path));  // NOLINT(cppcoreguidelines-pro-type-const-cast)
}

std::set<std::string> groups_of(const JsonValue& map) {
    std::set<std::string> out;
    if (const auto* bring = map.find("bring")) {
        if (const auto* ships = bring->find("ships")) {
            if (const auto id = text_in(*ships, "group"); !id.empty()) {
                out.insert(id);
            }
        }
    }
    const auto look = [&](const std::vector<JsonValue>& effects) {
        for (const JsonValue& e : effects) {
            if (const std::string id = text_in(e, "group"); text_in(e, "do") == "create_ships" && !id.empty()) {
                out.insert(id);
            }
        }
    };
    look(list_in(map, "at_start"));
    for (const std::string_view list : {"goals", "triggers"}) {
        for (const JsonValue& v : list_in(map, list)) {
            look(list_in(v, "then"));
        }
    }
    return out;
}

JsonValue value_of(const Slot& slot, std::string_view word) {
    if (slot.kind == SlotKind::truth) {
        return truth_value(word == "true");
    }
    return slot.numbered ? number_value(word.front() - '0') : text_value(word);
}

bool sends_raid(const JsonValue& map, std::string_view who) {
    return (who == campaign::kInvaders || who == campaign::kMonsters) &&
           index_of(list_in(map, "empires"), who) == kNoIndex;
}

bool ship_fits(const JsonValue& map, std::string_view kind, std::string_view who) {
    return sends_raid(map, who) ? kind == (who == campaign::kInvaders ? "invader" : "monster")
                                : kind != "invader" && kind != "monster";
}

JsonValue design_of(const ReadyShip& ship, std::string_view id) {
    if (ship.raider >= 0) {
        return object_of({{"id", text_value(id)},
                          {"kind", text_value(ship.kind)},
                          {ship.kind == "invader" ? "hull" : "monster", number_value(ship.raider)}});
    }
    if (ship.hull < 0) {
        return object_of({{"id", text_value(id)}, {"kind", text_value(ship.kind)}});
    }
    constexpr int kEarlyGun = 3;  // of the game's list of weapons; every hull has room for so many of them
    return object_of({{"id", text_value(id)},
                      {"hull", number_value(ship.hull)},
                      {"weapons", list_of({object_of({{"number", number_value(kEarlyGun)},
                                                      {"count", number_value(ship.guns)},
                                                      {"arc", text_value("all")}})})}});
}

std::string_view group_name(const JsonValue& v) noexcept {
    for (const std::string_view name : {"all", "any", "some"}) {
        const JsonValue* list = v.find(name);
        if (list != nullptr && list->is_array() && !list->items.empty() &&
            (name == "some" ? only(v, {"some", "count"}) : v.members.size() == 1)) {
            return name;
        }
    }
    return {};
}

bool fits(const JsonValue& part, const Form& form, std::string_view name) {
    if ((form.name == "allow" || form.name == "forbid") &&
        (text_in(part, "kind") != "leader" || !whole_in(part, "number"))) {
        return false;  // leave technology rules and lists as written
    }
    return std::ranges::all_of(part.members, [&](const JsonMember& member) {
        const auto& [called, value] = member;
        if (called == name) {
            return true;
        }
        if (called == "of_start") {  // in the place of a number that is not there
            return std::ranges::any_of(form.slots,
                                       [&](const Slot& s) { return s.share && part.find(s.member) == nullptr; });
        }
        const Slot* slot = form.slot(called);
        if (called == "event" || called == "goal" || called == "scene") {  // one of them, as "after" has it
            const auto past = std::ranges::find(form.slots, SlotKind::past, &Slot::kind);
            slot = past != form.slots.end() ? &*past : slot;
            const auto count = std::ranges::count_if(part.members, [](const JsonMember& m) {
                return m.key == "event" || m.key == "goal" || m.key == "scene";
            });
            return slot != nullptr && count == 1;
        }
        return slot != nullptr && !slot->of_count && !(slot->kind == SlotKind::building && value.is_array());
    });
}

}  // namespace openmoo2::editor::rule_parts
