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
#include "openmoo2/sim/outlook.hpp"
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

constexpr std::int16_t kLastBuilding = 48;
constexpr std::int16_t kLastSpecial = -20;  // the codes of everything that is no building, no design and no ship
constexpr std::int16_t kFirstDesign = -50, kLastDesign = -54, kFirstShip = -100;

// The names of all items that can stand in a building list: of the data, and of his own designs.
void fill_items(const Session& session, const save::SaveFile& copy, sim::PlayerId person, mods::OrderFacts& out) {
    ui::ColoniesListTexts texts;
    if (session.assets) {
        auto e = session.assets->e_strings();
        auto tech = session.assets->shown_tech_names();
        if (e && tech) {
            texts = {.e = *e, .tech = *tech, .queued = session.assets->queued_ship_names()};
        }
    }
    const auto add = [&out](std::int16_t code, std::string name) {
        out.items.emplace(mods::item_number(code), name.empty() ? std::string{"-"} : std::move(name));
    };
    for (std::int16_t code = kLastSpecial; code <= kLastBuilding; ++code) {
        if (code != 0 && code != sim::kQueueEmpty) {
            sim::ColoniesListRow row;
            row.item = code;
            add(code, printed(session, texts.item_name(row)));
        }
    }
    const auto& raw = copy.players.at(person).raw;
    for (std::int16_t code = kFirstDesign; code >= kLastDesign; --code) {
        constexpr std::size_t kDesignBytes = 99, kDesignName = 16;
        const std::size_t at =
            save::kPlayerDesignNamesOffset + kDesignBytes * static_cast<std::size_t>(kFirstDesign - code);
        std::string name;
        for (std::size_t i = at; i < at + kDesignName && i < raw.size() && raw[i] != 0; ++i) {
            name.push_back(static_cast<char>(raw[i]));
        }
        add(code, data_name(session, name));
    }
    // One of them has a name of its own in each list: the kind is enough here.
    add(kFirstShip, session.language == Language::german ? "Schiff" : "ship");
}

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

// What stands in the lists of his colonies, which buildings they have and what their people do: out of the records.
void fill_colonies(const save::SaveFile& copy, const sim::ColoniesListView& colonies, mods::OrderFacts& out,
                   WindowKeys& keys) {
    constexpr std::size_t kQueue = 0x115, kSoldAt = 0x167;  // the stardate of the last sale
    const auto today = static_cast<std::uint16_t>(save::full_stardate(copy));
    for (const sim::ColoniesListRow& row : colonies.rows) {
        mods::OrderFacts::Colony& colony = out.colonies.emplace_back();
        std::vector<std::int16_t>& codes = keys.lists.emplace_back();
        keys.colonies.push_back(row.colony);
        const auto& raw = copy.colonies.at(row.colony).raw;
        for (std::size_t i = 0; i < sim::kQueueSlots; ++i) {
            const auto code =
                static_cast<std::int16_t>(raw[kQueue + 2 * i] | static_cast<unsigned>(raw[kQueue + 2 * i + 1]) << 8U);
            if (code != sim::kQueueEmpty) {
                codes.push_back(code);
                colony.list.push_back(mods::item_number(code));
            }
        }
        for (std::int16_t id = 1; id <= kLastBuilding; ++id) {
            if (raw[save::kColonyBuildingOffset + static_cast<std::size_t>(id)] != 0) {
                colony.buildings.push_back(id);
            }
        }
        colony.sold = (raw[kSoldAt] | static_cast<unsigned>(raw[kSoldAt + 1]) << 8U) == today;
        for (const sim::PopSight& pop : row.view.pops) {
            if (pop.employed && pop.job < colony.people.size()) {
                ++colony.people.at(pop.job);
            }
        }
    }
}

// What one of them can build now, and what its first item costs.
void fill_offers(const OrderSource& source, std::size_t colony, mods::OrderFacts& out, const WindowKeys& keys) {
    const save::SaveFile& copy = *source.copy;
    const bool tactical_off =
        copy.header.raw.size() <= save::kTacticalOffOffset || copy.header.raw[save::kTacticalOffOffset] != 0;
    const std::uint16_t record = keys.colonies.at(colony - 1);
    const auto view = sim::build_screen_view(*source.state, *source.rules, source.person, record, tactical_off,
                                             sim::BuildParts::lists);
    if (!view) {
        OPENMOO2_LOG_WARN("app", "nothing to build for a mod: {}", view.error());
        return;
    }
    mods::OrderFacts::Colony& to = out.colonies.at(colony - 1);
    for (const std::int16_t code : offered(*view)) {
        to.can_build.push_back(mods::item_number(code));
    }
    std::ranges::sort(to.can_build);
    to.price = sim::price_to_buy(*source.state, *source.rules, source.person, record);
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

mods::OrderFacts order_facts(const Session& session, OrderSource source, WindowKeys& keys) {
    mods::OrderFacts out;
    source.state->movement_shell.nebulae_asked = true;  // nobody reads the trips of this copy
    out.tax = source.copy->players.at(source.person).raw[kPlayerTax];
    out.fetch = [&session, &keys, source = std::move(source)](mods::OrderFacts& facts, mods::OrderPart part,
                                                              std::size_t colony) {
        const log::Mark mark{"[facts for a mod, nothing is changed] "};
        const save::SaveFile& copy = *source.copy;
        switch (part) {
            case mods::OrderPart::choices:
                fill_choices(session, copy, source.person, *source.rules, facts, keys);
                break;
            case mods::OrderPart::colonies:
                fill_colonies(copy, *source.colonies, facts, keys);
                break;
            case mods::OrderPart::offers:
                fill_offers(source, colony, facts, keys);
                break;
            case mods::OrderPart::items:
                fill_items(session, copy, source.person, facts);
                break;
            case mods::OrderPart::stars:
                if (const auto game = save::to_game_state(copy, "<copy>")) {
                    fill_stars(session, copy, sim::galaxy_view(*game, source.person, source.view), source.person, facts,
                               keys);
                    fill_fleets(session, copy, source.person, facts, keys);
                } else {
                    OPENMOO2_LOG_WARN("app", "no stars for a mod: {}", game.error().message);
                }
                break;
            case mods::OrderPart::leaders:
                fill_leaders(session, copy, source.person, *source.rules, source.view, *source.colonies, facts, keys);
                break;
        }
    };
    return out;
}

}  // namespace openmoo2::app
