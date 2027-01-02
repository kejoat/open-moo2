// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What one colony and one star system look like to a viewer, read from a save and range checked.
#include "openmoo2/save/colony_state.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::save {
namespace {

// Every refusal of this file: a record the screens cannot show.
SaveError error(std::string_view file, std::uint64_t offset, const std::string& detail) {
    OPENMOO2_LOG_DEBUG("save", "{}: colony or system view refused at offset 0x{:X}: {}", log::untrusted(file), offset,
                       detail);
    return {.code = SaveErrorCode::count_out_of_range,
            .file = std::string{file},
            .offset = offset,
            .message = std::format("{}: at offset 0x{:X}: {}", file, offset, detail)};
}

// Little-endian values of a colony record.
std::uint16_t le16(std::span<const std::uint8_t> raw, std::size_t at) {
    return static_cast<std::uint16_t>(raw[at] | (raw[at + 1] << 8));
}
std::uint32_t le32(std::span<const std::uint8_t> raw, std::size_t at) {
    return static_cast<std::uint32_t>(le16(raw, at)) | (static_cast<std::uint32_t>(le16(raw, at + 2)) << 16);
}

constexpr std::size_t kStarWormholeOffset = 0x29;  // star: the wormhole's other end, 0xFF none
constexpr std::size_t kStarSpecialOffset = 0x28;
constexpr std::uint8_t kGuardSpecial = 9;  // star special: a monster guards the star
constexpr std::uint8_t kBlackHole = 6;     // star colour
constexpr std::uint8_t kMaxPlanetType = 9;
constexpr std::size_t kColonyOutpostOffset = 6;  // colony byte +6: non-zero = an outpost (static, #88)
constexpr std::uint8_t kMaxScenery = 2;
constexpr std::size_t kBlackoutEvent = 25;  // the event record of a blackout: byte 1 its state, 3 and 4 the star
constexpr std::uint32_t kPopBits = 0x0F;    // race nibble (empire number)
constexpr std::uint32_t kPopJobShift = 7;   // bits 7..8
constexpr std::uint32_t kPopEmployed = 0x200;
constexpr std::uint32_t kPopConquered = 0x400;

}  // namespace

// Whether an event stops all production at the star (Economy::production_blackout).
bool blackout_at(const SaveFile& save, std::uint8_t star) {
    constexpr std::size_t kState = 1, kTarget = 3;
    const std::size_t at = kEventOffset - kTailOffset + kBlackoutEvent * static_cast<std::size_t>(sim::kEventRecord);
    if (save.tail.size() < at + static_cast<std::size_t>(sim::kEventRecord)) {
        return false;
    }
    const std::uint8_t state = save.tail[at + kState];
    return (state == 2 || state == 4 || state == 6) &&
           (save.tail[at + kTarget] | save.tail[at + kTarget + 1] << 8) == star;
}

Expected<sim::ColonyView, SaveError> to_colony_view(const SaveFile& save, std::uint16_t colony, sim::PlayerId viewer,
                                                    const sim::ViewOptions& options, std::string_view name) {
    const std::size_t base = kColonyOffset + static_cast<std::size_t>(colony) * kColonySize;
    if (colony >= save.colonies.size() || !save.colonies[colony].used()) {
        return Unexpected{error(
            name,
            kColonyOffset + static_cast<std::size_t>(std::min<std::size_t>(colony, save.colonies.size())) * kColonySize,
            std::format("colony slot {} is {}", colony,
                        colony >= save.colonies.size() ? "outside the colony table" : "free"))};
    }
    const Colony& c = save.colonies[colony];
    const auto& raw = c.raw;
    const auto player_at = [&](std::size_t p) -> const Player* {
        return p < save.player_count && p < save.players.size() ? &save.players[p] : nullptr;
    };
    const Player* owner = player_at(c.owner);
    if (owner == nullptr) {
        return Unexpected{error(
            name, base, std::format("colony {}: owner {} outside the {} players", colony, c.owner, save.player_count))};
    }
    if (c.planet >= save.planet_count || c.planet >= save.planets.size()) {
        return Unexpected{
            error(name, base + 2,
                  std::format("colony {}: planet {} outside the {} planets", colony, c.planet, save.planet_count))};
    }
    // The values the screen draws; each one that would index past a picture table is refused.
    const Planet& planet = save.planets[c.planet];
    sim::ColonyView v;
    v.viewer = viewer;
    v.colony = colony;
    v.owner = c.owner;
    v.star = planet.star;
    v.orbit = planet.orbit;
    v.planet_type = raw[kColonyPlanetTypeOffset];
    v.whole_net = options.whole_net;
    v.replicator_industry = options.replicator_industry;
    v.scenery = planet.scenery;
    if (v.planet_type > kMaxPlanetType) {
        return Unexpected{
            error(name, base + kColonyPlanetTypeOffset,
                  std::format("colony {}: planet type value {} outside 0..{}", colony, v.planet_type, kMaxPlanetType))};
    }
    if (v.scenery > kMaxScenery) {
        return Unexpected{
            error(name, kPlanetOffset + c.planet * kPlanetSize + 9,
                  std::format("colony {}: scenery value {} outside 0..{}", colony, v.scenery, kMaxScenery))};
    }
    v.population = raw[kColonyPopulationOffset];
    if (v.population > sim::kMaxColonyPops) {
        return Unexpected{error(
            name, base + kColonyPopulationOffset,
            std::format("colony {}: population value {} outside 0..{}", colony, v.population, sim::kMaxColonyPops))};
    }
    v.owner_race = owner->raw[kPlayerRaceOffset];
    if (v.owner_race >= sim::kRaceCount) {
        return Unexpected{
            error(name, kPlayerOffset + c.owner * kPlayerSize + kPlayerRaceOffset,
                  std::format("colony {}: race value {} outside 0..{}", colony, v.owner_race, sim::kRaceCount - 1))};
    }
    v.government = owner->raw[kPlayerGovernmentOffset];
    for (std::size_t i = 0; i < sim::kBuildingFlagCount; ++i) {
        v.buildings[i] = raw[kColonyBuildingFlagsOffset + i] != 0;
    }
    const sim::EmpireLayout& layout = sim::layout_for_slots(save.players.size());
    for (std::size_t k = 0; k < v.population; ++k) {
        const std::uint32_t pop = le32(raw, kColonyPopOffset + 4 * k);
        // The race is the one of the empire named by the pop's race nibble (the owner's when that is no empire).
        const Player* pop_owner = player_at(pop & kPopBits);
        const std::uint8_t race = pop_owner != nullptr ? pop_owner->raw[kPlayerRaceOffset] : v.owner_race;
        sim::PopSight p;
        p.race = race < sim::kRaceCount ? race : v.owner_race;
        p.job = static_cast<std::uint8_t>(std::min<std::uint32_t>((pop >> kPopJobShift) & 3U, sim::kJobCount - 1));
        p.employed = (pop & kPopEmployed) != 0;
        p.conquered = (pop & kPopConquered) != 0;
        p.empire = static_cast<std::uint8_t>(pop & kPopBits);
        p.kind = p.empire == layout.native()    ? sim::PopKind::native
                 : p.empire == layout.android() ? sim::PopKind::android
                                                : sim::PopKind::ordinary;
        v.pops.push_back(p);
    }
    for (std::size_t k = 0; k < sim::kProductionKinds; ++k) {
        v.production[k] = {.total = le16(raw, kColonyProductionOffset + 2 * k),
                           .spent = raw[kColonySpentOffset + k],
                           .net = static_cast<std::int16_t>(le16(raw, kColonyNetOffset + 2 * k))};
    }
    v.pollution = static_cast<std::int16_t>(le16(raw, kColonyPollutionOffset));
    v.replicated = raw[kColonyReplicatedOffset];
    v.industry_taxed = static_cast<std::int16_t>(le16(raw, kColonyIndustryTaxOffset));
    v.at_rest = v.population == 0 || blackout_at(save, planet.star);
    if (planet.star < save.star_count && planet.star < save.stars.size()) {
        v.officer_assigned = sim::layout_for_slots(save.players.size()).empire(viewer) &&
                             sim::empire_u8(save.stars[planet.star].raw, kStarOfficerOffset, viewer) != 0xFF;
    }
    OPENMOO2_LOG_TRACE("save", "colony view {}: empire {}, planet {}, population {}", colony, v.owner, c.planet,
                       v.population);
    return v;
}

Expected<sim::StarSystemView, SaveError> to_star_system_view(const SaveFile& save, std::uint16_t star,
                                                             sim::PlayerId viewer, std::string_view name,
                                                             const sim::ViewOptions& options) {
    if (star >= save.star_count || star >= save.stars.size()) {
        return Unexpected{error(name, kStarOffset, std::format("star {} outside the {} stars", star, save.star_count))};
    }
    sim::StarSystemView v;
    v.star = star;
    v.viewer = viewer;
    v.all_seeing = viewer < save.players.size() && save.players[viewer].raw[kPlayerAllSeeingOffset] != 0;
    const Star& star_record = save.stars[star];
    v.name = star_record.name;
    v.star_class = star_record.color;
    v.stardate_x10 = full_stardate(save);  // the original takes all 32 bits here, too (0xEBEEB, #1604)
    v.gate_first = sim::empire_mask(star_record.raw, kStarGateFirstOffset) != 0;
    v.gate_second = sim::empire_mask(star_record.raw, kStarGateSecondOffset) != 0;
    v.gate_first_empires = static_cast<sim::EmpireMask>(sim::empire_mask(star_record.raw, kStarGateFirstOffset));
    v.gate_second_empires = static_cast<sim::EmpireMask>(sim::empire_mask(star_record.raw, kStarGateSecondOffset));
    for (std::size_t k = 0; k < save.player_count && k < save.players.size(); ++k) {
        v.leaders.push_back(save.players[k].leader);
        v.races.push_back(save.players[k].race);
    }
    if (viewer < save.players.size()) {
        v.viewer_colour = save.players[viewer].raw[kPlayerColourOffset];
    }
    // A black hole has no planets to show: its description stays, or the panel of its guard.
    const bool visited = sim::layout_for_slots(save.players.size()).empire(viewer) &&
                         sim::empire_mask_has(star_record.raw, kStarExploredOffset, viewer);
    const bool black_hole = star_record.color == kBlackHole;
    // An all-seeing viewer (the see-everything byte, or a hired officer with the lore skill) may view every star, as
    // the original's view check does; the galaxy map still names the unexplored ones in brackets.
    const bool sees_all = viewer < save.players.size() && sim::empire_sees_all(save.players[viewer].raw);
    v.explored = (visited || sees_all) && !black_hole;
    v.monster_guard = visited && black_hole && star_record.raw[kStarSpecialOffset] == kGuardSpecial;
    // The wormhole byte counts as a signed number: 0xFF (none) and every other value above 127 mean "no line"; a larger
    // Remake galaxy has stars above 127 (#475).
    const std::uint8_t partner = star_record.raw[kStarWormholeOffset];
    if (partner < 128 || (partner != 0xFF && partner < save.star_count)) {
        v.wormhole = true;
        if (partner < save.star_count && partner < save.stars.size()) {
            v.wormhole_end_name = save.stars[partner].name;
            v.wormhole_end_explored = sim::layout_for_slots(save.players.size()).empire(viewer) &&
                                      sim::empire_mask_has(save.stars[partner].raw, kStarExploredOffset, viewer);
        }
    }
    const auto known = [&](sim::PlayerId owner) {
        return owner == viewer ||
               (viewer < save.players.size() && sim::layout_for_slots(save.players.size()).empire(owner) &&
                sim::empire_u8(save.players[viewer].raw, kPlayerKnownOffset, owner) != 0);
    };
    // The five orbits: planet and, when there is one, its colony.
    for (std::size_t s = 0; s < sim::kOrbitSlots; ++s) {
        const std::uint16_t number = star_record.orbit[s];
        if (number >= save.planet_count || number >= save.planets.size()) {
            continue;
        }
        const Planet& planet = save.planets[number];
        sim::SystemSlot& slot = v.slots[s];
        slot.present = true;
        slot.planet_type = planet.type;
        slot.kind = planet.kind;
        slot.size = planet.size;
        slot.gravity = planet.gravity;
        slot.richness = planet.richness;
        slot.special = planet.special;
        slot.max_population = sim::base_max_population(planet.type, planet.size);
        if (planet.colony < save.colonies.size() && save.colonies[planet.colony].used()) {
            const Colony& colony = save.colonies[planet.colony];
            slot.colony = planet.colony;
            slot.owner = colony.owner;
            // What its owner, another human, has ordered in this turn does not show yet (#1617).
            const ColonyBefore* was = options.orders_of_others_hidden && colony.owner != viewer
                                          ? colony_before(save, planet.colony)
                                          : nullptr;
            slot.population = shown_population(save, planet.colony, viewer, options);
            if (colony.owner < save.players.size()) {
                slot.owner_race = save.players[colony.owner].race;
            }
            slot.own = slot.owner == viewer;
            slot.outpost = colony.raw[kColonyOutpostOffset] != 0;
            if (!slot.outpost && colony.raw[kColonyPlanetTypeOffset] <= kMaxPlanetType) {
                slot.planet_type = shown_planet_type(save, planet.colony, viewer, options);
            }
            if (slot.owner < save.players.size()) {
                slot.owner_colour = save.players[slot.owner].raw[kPlayerColourOffset];
            }
            for (std::size_t n = 0; n < sim::kSpecialBuildingOrder.size(); ++n) {
                const std::uint8_t id = sim::kSpecialBuildingOrder[n];
                if (was != nullptr ? ((was->buildings >> id) & 1U) != 0
                                   : colony.raw[kColonyBuildingFlagsOffset + id] != 0) {
                    slot.special_buildings.push_back(id);
                }
            }
            if (was != nullptr) {  // a gate sold in this turn: the masks of the star have lost it already (#2099)
                constexpr unsigned kGateFirstBuilding = 3, kGateSecondBuilding = 14;
                const auto bit = static_cast<sim::EmpireMask>(1U << colony.owner);
                if (((was->buildings >> kGateFirstBuilding) & 1U) != 0) {
                    v.gate_first = true;
                    v.gate_first_empires = static_cast<sim::EmpireMask>(v.gate_first_empires | bit);
                }
                if (((was->buildings >> kGateSecondBuilding) & 1U) != 0) {
                    v.gate_second = true;
                    v.gate_second_empires = static_cast<sim::EmpireMask>(v.gate_second_empires | bit);
                }
            }
            v.owner_known = v.owner_known || known(slot.owner);
        }
    }
    OPENMOO2_LOG_TRACE("save", "system view of star {} for empire {}: explored {}, wormhole {}", star, viewer,
                       v.explored, v.wormhole);
    return v;
}

void fill_viewer_populations(sim::StarSystemView& view, const SaveFile& save, const sim::Economy& economy) {
    if (view.star >= save.stars.size() || view.viewer >= save.players.size()) {
        return;
    }
    for (std::size_t s = 0; s < sim::kOrbitSlots; ++s) {
        const std::uint16_t planet = save.stars[view.star].orbit[s];
        if (view.slots[s].present && view.slots[s].kind == 3 && planet < save.planets.size()) {
            view.slots[s].max_population =
                static_cast<std::uint8_t>(std::clamp(economy.max_population(planet, view.viewer), 0, 255));
        }
    }
}

}  // namespace openmoo2::save
