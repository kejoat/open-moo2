// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The things that the orders of a mod can name, out of the person's own copy of the game (mod_order_facts.hpp).
#include "mod_order_facts.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <string_view>

#include "openmoo2/app/data_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/sim/explore.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"

namespace openmoo2::app {
namespace {

constexpr std::uint8_t kOrbit = 0;
constexpr std::size_t kShipKind = 0x11;     // 0 a warship, 1 a colony ship, 2 a transport, 4 an outpost ship
constexpr std::size_t kShipWeapons = 0x1C;  // eight places of eight bytes: the weapon's number, then how many
constexpr std::size_t kWeaponPlaces = 8, kWeaponBytes = 8;
constexpr std::size_t kColonyOwner = 0;
constexpr std::size_t kPlayerTax = 0x31;
constexpr std::uint8_t kFirstWar = 4;         // of the treaties in a player's record
constexpr std::uint8_t kLeaderOffered = 4;    // the status of a leader that is not in his service yet
constexpr std::size_t kFirstTechnology = 83;  // of the names of the technologies in the data
constexpr std::array<std::int16_t, 3> kSpecialPeople{-4, -5, -6};
constexpr std::size_t kMostListed = 999;  // as many as a script can name

// A name of the data for a window: without the marks and colour codes of its fonts, UTF-8.
std::string printed(const Session& session, std::string_view name) {
    std::string out;
    std::ranges::copy_if(name, std::back_inserter(out),
                         [](char c) { return static_cast<unsigned char>(c) >= 0x20 && c != 0x7F; });
    return data_name(session, out);
}

// ---- research ----

// The lines of the box of the research targets. A project that gives all of its technologies is one line.
void fill_choices(const Session& session, const save::SaveFile& copy, sim::PlayerId person, const sim::TurnRules& rules,
                  mods::OrderFacts& out, WindowKeys& keys) {
    const auto state = save::to_research_state(copy, "<copy>");
    const auto box =
        state ? sim::research_box_view(*state, person, rules.research) : Unexpected<std::string>{state.error().message};
    if (!box) {
        OPENMOO2_LOG_WARN("app", "no research targets for a mod: {}", box.error());
        return;
    }
    const auto names =
        session.assets ? session.assets->shown_tech_names() : Unexpected<std::string>{std::string{"no data is open"}};
    const auto name_of = [&](std::size_t at) {
        return names && at < (*names)->size() ? printed(session, (**names)[at]) : std::string{};
    };
    for (const sim::ResearchSlot& slot : box->slots) {
        for (std::size_t i = 0; slot.present && i < slot.lines.size(); ++i) {
            const sim::ResearchLine& line = slot.lines[i];
            out.choices.push_back({.name = name_of(line.app != 0 ? kFirstTechnology + line.app : slot.field),
                                   .technology = line.app,
                                   .cost = slot.remaining,
                                   .chosen = slot.target && (slot.all_lines || line.bright)});
            keys.choices.emplace_back(slot.field, line.app);
            if (slot.all_lines) {
                break;
            }
        }
    }
}

// ---- colonies ----

// The names of the items of building lists: of the data, and of his own designs.
class ItemNames {
public:
    ItemNames(const Session& session, mods::OrderFacts& out) : session_(session), out_(out) {
        if (session.assets) {
            auto e = session.assets->e_strings();
            auto tech = session.assets->shown_tech_names();
            if (e && tech) {
                texts_ = {.e = *e, .tech = *tech, .queued = session.assets->queued_ship_names()};
            }
        }
    }
    void note(std::int16_t code, const sim::BuildScreenView& view, const save::SaveFile& copy) {
        const std::int64_t number = mods::item_number(code);
        if (out_.items.contains(number)) {
            return;
        }
        constexpr std::int16_t kFirstDesign = -50, kFirstShip = -100;
        constexpr std::size_t kDesignBytes = 99, kDesignName = 16;
        std::string name;
        if (code <= kFirstShip) {  // one of them has a name of its own in each list: the kind is enough here
            name = session_.language == Language::german ? "Schiff" : "ship";
        } else if (code <= kFirstDesign) {
            const std::size_t at =
                save::kPlayerDesignNamesOffset + kDesignBytes * static_cast<std::size_t>(kFirstDesign - code);
            const auto& raw = copy.players.at(view.viewer).raw;
            for (std::size_t i = at; i < at + kDesignName && i < raw.size() && raw[i] != 0; ++i) {
                name.push_back(static_cast<char>(raw[i]));
            }
            name = data_name(session_, name);
        } else {
            sim::ColoniesListRow row;
            row.item = code;
            name = printed(session_, texts_.item_name(row));
        }
        out_.items.emplace(number, std::move(name));
    }

private:
    const Session& session_;
    mods::OrderFacts& out_;
    ui::ColoniesListTexts texts_{};
};

// What the colony can put into its list now, as the build screen offers it. What that screen asks about first is left
// out: a mod gets no question of the program.
std::vector<std::int16_t> offered(const sim::BuildScreenView& view) {
    std::vector<std::int16_t> out = view.building_ids;
    if (view.building11_listed) {
        out.push_back(sim::kColonyBaseBuilding);
    }
    out.push_back(sim::kQueueTradeGoods);
    out.push_back(sim::kQueueHousing);
    for (const sim::BuildListEntry& e : view.ships) {
        if (!e.dim && e.code != sim::kQueueGap && e.code != sim::kQueueEmpty) {
            out.push_back(e.code);
        }
    }
    const bool full = view.population >= view.max_population;
    std::erase_if(out, [&](std::int16_t code) {
        const bool once = code > 0 || code == sim::kQueueTradeGoods || code == sim::kQueueHousing;
        const bool listed = std::ranges::find(view.queue, code) != view.queue.end();
        return (once && listed && code != sim::kColonyBaseBuilding) ||
               (full && std::ranges::find(kSpecialPeople, code) != kSpecialPeople.end());
    });
    return out;
}

Expected<mods::OrderFacts::Colony, std::string> facts_of(const save::SaveFile& copy, sim::TurnState& state,
                                                         const sim::ColoniesListRow& row, const sim::TurnRules& rules,
                                                         sim::PlayerId person, ItemNames& names, WindowKeys& keys) {
    const bool tactical_off =
        copy.header.raw.size() <= save::kTacticalOffOffset || copy.header.raw[save::kTacticalOffOffset] != 0;
    const auto view = sim::build_screen_view(state, rules, person, row.colony, tactical_off);
    if (!view) {
        return Unexpected{view.error()};
    }
    mods::OrderFacts::Colony out;
    std::vector<std::int16_t>& codes = keys.lists.emplace_back();
    for (const std::int16_t code : view->queue) {
        if (code != sim::kQueueEmpty) {
            codes.push_back(code);
            out.list.push_back(mods::item_number(code));
            names.note(code, *view, copy);
        }
    }
    for (const std::int16_t code : offered(*view)) {
        out.can_build.push_back(mods::item_number(code));
        names.note(code, *view, copy);
    }
    std::ranges::sort(out.can_build);
    const auto& raw = copy.colonies[row.colony].raw;
    constexpr std::int16_t kLastBuilding = 48;
    for (std::int16_t id = 1; id <= kLastBuilding; ++id) {
        if (raw[save::kColonyBuildingOffset + static_cast<std::size_t>(id)] != 0) {
            out.buildings.push_back(id);
            names.note(id, *view, copy);
        }
    }
    if (const sim::CommandResult buy = sim::preview_buy(state, rules, person, row.colony); buy.ok()) {
        out.price = buy.bc;
    }
    for (const sim::PopSight& p : row.view.pops) {
        if (p.employed && p.job < out.people.size()) {
            ++out.people.at(p.job);
        }
    }
    return out;
}

// ---- stars, fleets, leaders ----

// The stars that he has a name for. One is open for a fleet that a mod sends when he has been there, nobody else has a
// colony there that he knows of, and nothing there is known to be dangerous.
void fill_stars(const Session& session, const save::SaveFile& copy, const sim::GalaxyView& map, sim::PlayerId person,
                mods::OrderFacts& out, WindowKeys& keys) {
    sim::PerEmpire<bool> war_owner{}, war_colour{};
    const auto& me = copy.players[person].raw;
    for (std::size_t p = 0; p < std::min<std::size_t>(copy.players.size(), war_owner.size()); ++p) {
        if (p != person && sim::empire_u8(me, save::kPlayerTreatyOffset, p) >= kFirstWar) {
            war_owner[p] = true;
            const std::uint8_t colour = copy.players[p].raw[save::kPlayerColourOffset];
            if (colour < war_colour.size()) {
                war_colour[colour] = true;
            }
        }
    }
    const std::vector<bool> danger = sim::known_danger(map, war_owner, war_colour);
    std::vector<std::int64_t> own(map.stars.size(), 0);
    std::vector<bool> others(map.stars.size(), false);
    for (const save::Colony& c : copy.colonies) {
        const std::size_t star =
            c.used() && c.planet < copy.planets.size() ? copy.planets[c.planet].star : map.stars.size();
        if (star < map.stars.size()) {
            own[star] += c.raw[kColonyOwner] == person ? 1 : 0;
            others[star] = others[star] || c.raw[kColonyOwner] != person;
        }
    }
    for (std::size_t s = 0; s < map.stars.size() && out.stars.size() < kMostListed; ++s) {
        const sim::StarSight& star = map.stars[s];
        if (!save::star_name_known(copy, person, s) && own[s] == 0) {
            continue;
        }
        out.stars.push_back({.name = data_name(session, copy.stars[s].name),
                             .colonies = own[s],
                             .explored = star.explored,
                             .open = star.explored && star.spectral != sim::StarClass::black_hole && !others[s] &&
                                     !(s < danger.size() && danger[s])});
        keys.stars.push_back(static_cast<std::uint16_t>(s));
    }
}

// His ships in orbit that wait for an order, star by star. Those that explore by themselves have one.
void fill_fleets(const Session& session, const save::SaveFile& copy, sim::PlayerId person, mods::OrderFacts& out,
                 WindowKeys& keys) {
    std::map<std::size_t, std::vector<std::uint16_t>> at;  // by the place of the star in the list
    for (std::size_t i = 0; i < copy.ships.size(); ++i) {
        const save::Ship& ship = copy.ships[i];
        const auto slot = static_cast<std::uint16_t>(i);
        const auto star = std::ranges::find(keys.stars, ship.star_or_trip);
        if (!waits_in_orbit(ship, person) || star == keys.stars.end()) {
            continue;
        }
        const auto place = static_cast<std::size_t>(star - keys.stars.begin());
        out.stars[place].armed += armed_ship(ship) ? 1 : 0;
        if (std::ranges::none_of(session.scouts,
                                 [&](const Scout& s) { return s.empire == person && s.ship == slot; })) {
            at[place].push_back(slot);
        }
    }
    for (auto& [place, ships] : at) {
        mods::OrderFacts::Fleet fleet{.star = static_cast<std::int64_t>(place) + 1,
                                      .ships = static_cast<std::int64_t>(ships.size())};
        for (const std::uint16_t slot : ships) {
            const save::Ship& ship = copy.ships[slot];
            constexpr std::uint8_t kColonyShip = 1, kTransport = 2, kOutpostShip = 4;
            const std::uint8_t kind = ship.raw[kShipKind];
            fleet.armed += armed_ship(ship) ? 1 : 0;
            fleet.settlers += kind == kColonyShip || kind == kOutpostShip ? 1 : 0;
            fleet.transports += kind == kTransport ? 1 : 0;
        }
        out.fleets.push_back(fleet);
        keys.fleets.push_back(std::move(ships));
    }
}

void fill_leaders(const Session& session, const save::SaveFile& copy, sim::PlayerId person, const sim::TurnRules& rules,
                  const sim::ViewOptions& options, const sim::ColoniesListView& colonies, mods::OrderFacts& out,
                  WindowKeys& keys) {
    const auto view = save::to_leaders_view(copy, person, rules.economy, rules.leaders, "<copy>", sim::kNoLeaderStar,
                                            save::WaitingHeroes::hidden, options);
    if (!view) {
        OPENMOO2_LOG_WARN("app", "no leaders for a mod: {}", view.error().message);
        return;
    }
    for (std::size_t kind = 0; kind < view->rows.size(); ++kind) {
        for (const sim::LeaderRow& row : view->rows.at(kind)) {
            if (row.status == kLeaderOffered) {
                continue;
            }
            const bool governs = kind == 1;
            std::int64_t colony = 0;
            if (governs && row.place_index >= 0) {
                const auto at = std::ranges::find(colonies.rows, static_cast<std::uint16_t>(row.place_index),
                                                  &sim::ColoniesListRow::star);
                colony = at == colonies.rows.end() ? 0 : (at - colonies.rows.begin()) + 1;
            }
            out.leaders.push_back(
                {.name = data_name(session, row.name), .level = row.level, .governs = governs, .colony = colony});
            keys.leaders.push_back(row.record);
        }
    }
}

}  // namespace

bool armed_ship(const save::Ship& ship) {
    if (ship.raw[kShipKind] != 0) {
        return false;
    }
    for (std::size_t w = 0; w < kWeaponPlaces; ++w) {
        const std::size_t at = kShipWeapons + kWeaponBytes * w;
        if ((ship.raw[at] != 0 || ship.raw[at + 1] != 0) && ship.raw[at + 2] != 0) {
            return true;
        }
    }
    return false;
}

bool waits_in_orbit(const save::Ship& ship, std::size_t empire) {
    return ship.used() && ship.owner == empire && ship.mode == kOrbit;
}

Expected<mods::OrderFacts, std::string> order_facts(const Session& session, const save::SaveFile& copy,
                                                    sim::TurnState& state, const sim::ColoniesListView& colonies,
                                                    const sim::TurnRules& rules, sim::PlayerId person,
                                                    const sim::ViewOptions& view, WindowKeys& keys) {
    mods::OrderFacts out;
    const log::Mark mark{"[facts for a mod, nothing is changed] "};
    state.movement_shell.nebulae_asked = true;  // nobody reads the trips of this copy
    out.tax = copy.players.at(person).raw[kPlayerTax];
    fill_choices(session, copy, person, rules, out, keys);
    ItemNames names(session, out);
    for (const sim::ColoniesListRow& row : colonies.rows) {
        auto colony = facts_of(copy, state, row, rules, person, names, keys);
        if (!colony) {
            return Unexpected{colony.error()};
        }
        out.colonies.push_back(std::move(*colony));
        keys.colonies.push_back(row.colony);
    }
    const auto game = save::to_game_state(copy, "<copy>");
    if (!game) {
        return Unexpected{game.error().message};
    }
    fill_stars(session, copy, sim::galaxy_view(*game, person, view), person, out, keys);
    fill_fleets(session, copy, person, out, keys);
    fill_leaders(session, copy, person, rules, view, colonies, out, keys);
    return out;
}

}  // namespace openmoo2::app
