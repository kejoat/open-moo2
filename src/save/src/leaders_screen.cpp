// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leaders screen's view of a save (the two tabs, star map, systems, fleets) and the panels of offers and notices.
#include "openmoo2/save/leaders_screen.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <optional>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/fleet_details.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::save {
namespace {

constexpr int kLeaderRecords = 67;
constexpr int kStatusOffset = 0x39;
constexpr int kEmployerOffset = 0x3A;
constexpr int kOffered = 4;        // status: for hire
constexpr int kWaitingAtStar = 5;  // status: nobody has found this hero yet; his employer byte is 0
constexpr int kKindOffset = 0x23;
constexpr int kTimerOffset = 0x37;
constexpr int kAssignedOffset = 0x35;
constexpr int kPlayerTreasuryOffset = 0x32;
constexpr int kPlayerOfferOffset = 0x5A1;
constexpr int kGiftOffset = 0x2E;
constexpr int kGovernmentLeader = 0x2F;  // brings the next government instead of a technology
constexpr std::size_t kTitleOffset = 0x0F;
constexpr std::size_t kTitleLength = 20;
constexpr int kCommonSkillsOffset = 0x26;
constexpr int kSpecialSkillsOffset = 0x2A;
constexpr std::uint8_t kBlackHole = 6;
constexpr std::uint8_t kBrownStar = 5;
constexpr std::size_t kStarMarkOffset = 0x14;
constexpr std::size_t kStarVisitedOffset = 0x33;
constexpr int kShipModeAt = 0x64;  // ship record: 4 = in the queue of a colony for a refit
constexpr int kShipStarAt = 0x65;
constexpr int kShipInRefit = 4;
constexpr std::size_t kPilotSkill = 30;  // number of the plain skill; the better one follows it

// A text of a leader record (name or title), up to its end mark.
std::string record_name(const sim::RecordTable& leaders, int lid, std::size_t offset = 0,
                        std::size_t length = kLeaderNameLength) {
    const auto record = leaders.record(lid);
    std::string name;
    for (std::size_t i = offset; i < offset + length && i < record.size() && record[i] != 0; ++i) {
        name.push_back(static_cast<char>(record[i]));
    }
    return name;
}

// The facts of one leader's panel but its post.
sim::LeaderRow leader_row(const sim::Economy& economy, const sim::RecordTable& leaders, const sim::Leaders& rules_view,
                          const sim::LeaderRules& leader_rules, int me, int lid) {
    sim::LeaderRow row;
    row.record = static_cast<std::uint8_t>(lid);
    row.status = static_cast<std::uint8_t>(leaders.i8(lid, kStatusOffset));
    row.timer = static_cast<std::int8_t>(leaders.i8(lid, kTimerOffset));
    row.level = static_cast<std::uint8_t>(economy.officer_level(lid));
    row.cost = rules_view.officer_cost(me, lid);
    row.no_place = row.status == kOffered && !rules_view.has_place(lid, me, true);
    row.upkeep = economy.officer_upkeep(me, lid);
    row.name = record_name(leaders, lid);
    row.title = record_name(leaders, lid, kTitleOffset, kTitleLength);
    // The kind's own skills first, then the common ones, each in table order (docs/re/leaders-screen.md).
    const auto common = leaders.u32(lid, kCommonSkillsOffset);
    const auto special = leaders.u32(lid, kSpecialSkillsOffset);
    const auto add = [&](int wanted_kind, std::uint32_t word) {
        for (std::size_t i = 0; i < sim::kLeaderSkillCount; ++i) {
            const auto& s = leader_rules.skills[i];
            if (s[0] != wanted_kind || (static_cast<std::uint32_t>(s[1]) & word) == 0) {
                continue;
            }
            const int divisor = std::max(s[3], 1);
            const int steps = (row.level + 1 + divisor - 1) / divisor;
            int value = steps * s[2] / 10;
            if (leader_rules.fix_navigator_text && (i == kPilotSkill || i == kPilotSkill + 1)) {
                value = row.level / (i == kPilotSkill ? 4 : 3) + 1;  // what Movement::officer_bonus adds
            }
            row.skills.push_back({static_cast<std::uint8_t>(i), value});
        }
    };
    add(leaders.u8(lid, kKindOffset) == 0 ? 1 : 2, special);
    add(0, common);
    return row;
}

// The tables the leader rules work on, copied from the economy state.
sim::LeaderState leader_state_of(const sim::EconomyState& state) {
    sim::LeaderState out;
    out.leaders = state.leaders;
    out.players = state.players;
    out.ships = state.ships;
    out.stars = state.stars;
    return out;
}

}  // namespace

std::size_t set_leader_titles(SaveFile& save, std::span<const std::array<std::uint8_t, 59>> pool) {
    std::size_t changed = 0;
    for (std::size_t lid = 0; lid < std::min(pool.size(), kLeaderCount); ++lid) {
        const std::size_t at = kLeaderOffset - kStarGapOffset + lid * kLeaderRecordSize + kTitleOffset;
        if (at + kTitleLength > save.star_gap.size()) {
            break;
        }
        bool other = false;
        for (std::size_t k = 0; k < kTitleLength; ++k) {
            const std::uint8_t c = k + 1 < kTitleLength ? pool[lid][kTitleOffset + k] : std::uint8_t{0};
            other = other || save.star_gap[at + k] != c;
            save.star_gap[at + k] = c;
            if (c == 0) {
                break;
            }
        }
        changed += other ? 1 : 0;
    }
    OPENMOO2_LOG_DEBUG("save", "leader titles of the data put into the game: {} of {} records differed", changed,
                       pool.size());
    return changed;
}

Expected<sim::LeadersView, SaveError> to_leaders_view(const SaveFile& save, sim::PlayerId viewer,
                                                      const sim::EconomyRules& economy_rules,
                                                      const sim::LeaderRules& leader_rules, std::string_view name,
                                                      std::int16_t shown_star, WaitingHeroes waiting,
                                                      const sim::ViewOptions& options) {
    auto state = to_economy_state_for(save, viewer, options, name);
    if (!state) {
        return Unexpected<SaveError>{state.error()};
    }
    auto block = read_galaxy_block(save, name);
    if (!block) {
        return Unexpected<SaveError>{block.error()};
    }
    const sim::Economy economy(*state, economy_rules);
    sim::LeaderState leader_state = leader_state_of(*state);
    const sim::Leaders leader_rules_view(leader_state, leader_rules);
    sim::LeadersView view;
    view.viewer = viewer;
    view.map_scale = block->whole_galaxy_scale;
    const MapShift shift = small_map_shift(*block);
    const auto& leaders = state->leaders;
    const int me = static_cast<int>(viewer);

    // The viewer's leaders, a row per panel of each tab, with their post's name.
    for (int lid = 0; lid < kLeaderRecords; ++lid) {
        const int status = leaders.i8(lid, kStatusOffset);
        if (leaders.i8(lid, kEmployerOffset) != me || (status < 0 && status != 4) ||
            (status == kWaitingAtStar && waiting == WaitingHeroes::hidden)) {
            continue;
        }
        view.records.push_back(static_cast<std::uint8_t>(lid));
        const int kind = leaders.u8(lid, kKindOffset);
        if (kind > 1) {
            continue;
        }
        // HIRE is lit for every offer of the kind, also one that finds no panel (0x9427B).
        view.offer_waiting[static_cast<std::size_t>(kind)] =
            view.offer_waiting[static_cast<std::size_t>(kind)] || status == 4;
        if (view.rows[static_cast<std::size_t>(kind)].size() >= sim::kLeaderPanels) {
            continue;
        }
        sim::LeaderRow row = leader_row(economy, leaders, leader_rules_view, leader_rules, me, lid);
        if (status == 1) {
            const int at = leaders.i16(lid, kAssignedOffset);
            row.place_index = static_cast<std::int16_t>(at);
            if (kind == 0 && at >= 0 && static_cast<std::size_t>(at) < save.ships.size()) {
                row.place = save.ships[static_cast<std::size_t>(at)].name;
                const int star = state->ships.i16(at, kShipStarAt);
                if (state->ships.u8(at, kShipModeAt) == kShipInRefit && star >= 0 &&
                    static_cast<std::size_t>(star) < save.stars.size()) {
                    row.refit_at = save.stars[static_cast<std::size_t>(star)].name;
                }
            } else if (kind == 1 && at >= 0 && static_cast<std::size_t>(at) < save.stars.size()) {
                row.place = save.stars[static_cast<std::size_t>(at)].name;
            }
        }
        view.rows[static_cast<std::size_t>(kind)].push_back(std::move(row));
    }

    // Treasury, capital and the small star map.
    const std::size_t star_count = std::min<std::size_t>(save.star_count, save.stars.size());
    if (viewer < save.players.size()) {
        const auto& me_raw = save.players[viewer].raw;
        view.treasury = static_cast<std::int32_t>(state->players.u32(me, kPlayerTreasuryOffset));
        const std::size_t capital = static_cast<std::size_t>(me_raw[kPlayerCapitalOffset]) |
                                    (static_cast<std::size_t>(me_raw[kPlayerCapitalOffset + 1]) << 8);
        if (capital < save.planets.size() && save.planets[capital].star < star_count) {
            view.capital_star = static_cast<std::int16_t>(save.planets[capital].star);
        }
    }
    const bool all_seeing = viewer < save.players.size() && sim::empire_sees_all(save.players[viewer].raw);
    for (std::size_t s = 0; s < star_count; ++s) {
        const Star& star = save.stars[s];
        sim::LeadersStar out;
        out.map.x = static_cast<std::uint16_t>(star.x + shift.x);
        out.map.y = static_cast<std::uint16_t>(star.y + shift.y);
        out.map.name = star.name;
        out.map.explored = sim::empire_mask_has(star.raw, kStarVisitedOffset, viewer) || all_seeing;
        out.map.black_hole = star.color == kBlackHole;
        const std::uint8_t owner = star.raw[kStarMarkOffset];
        const bool has_home = sim::layout_for_slots(save.players.size()).empire(owner) && owner < save.players.size();
        if (has_home) {
            out.map.home_colour = static_cast<std::int8_t>(save.players[owner].raw[kPlayerColourOffset]);
        }
        if (star.color == kBlackHole) {
            out.map.marker = 10;
        } else if (star.color == kBrownStar && !(has_home && options.owners_at_brown_stars)) {
            out.map.marker = 8;
        } else if (has_home) {
            out.map.marker = sim::colour_picture(save.players[owner].raw[kPlayerColourOffset]);
        }
        const std::uint8_t lid = sim::empire_u8(star.raw, kStarLeaderOffset, viewer);
        if (lid < kLeaderRecords) {
            out.leader = record_name(leaders, lid);
            out.leader_eta = leaders.i8(lid, kTimerOffset);
        }
        view.stars.push_back(std::move(out));
    }
    if (auto fleets = to_fleets_view(save, viewer, name, options)) {
        view.fleets = std::move(*fleets);
    }
    // The system displays: every star with a colony of the viewer (the map click picks only those), the capital's and
    // the one the screen opens on.
    view.has_colony.assign(view.stars.size(), false);
    for (const Colony& colony : save.colonies) {
        if (!colony.used() || colony.owner != viewer || colony.planet >= save.planets.size()) {
            continue;
        }
        const std::size_t star = save.planets[colony.planet].star;
        if (star < view.has_colony.size()) {
            view.has_colony[star] = true;
        }
    }
    std::optional<sim::GalaxyView> galaxy;
    if (auto game = to_game_state(save, name)) {
        galaxy = sim::galaxy_view(*game, viewer, options);
    }
    for (std::size_t s = 0; s < view.stars.size(); ++s) {
        if (!view.has_colony[s] && static_cast<std::int16_t>(s) != view.capital_star &&
            static_cast<std::int16_t>(s) != shown_star) {
            continue;
        }
        auto system = to_star_system_view(save, static_cast<std::uint16_t>(s), viewer, name, options);
        if (!system) {
            return Unexpected<SaveError>{system.error()};
        }
        fill_viewer_populations(*system, save, economy);
        if (galaxy) {
            sim::fill_system_fleets(*system, *galaxy);
        }
        view.systems.push_back(std::move(*system));
    }
    OPENMOO2_LOG_TRACE("save", "leaders view of empire {}: {} leaders, {} stars, {} systems", viewer,
                       view.records.size(), view.stars.size(), view.systems.size());
    return view;
}

Expected<sim::LeadersView, SaveError> to_leaders_view_after(const SaveFile& opened, sim::PlayerId viewer,
                                                            const sim::TurnRules& rules,
                                                            const std::vector<sim::LeaderStep>& steps,
                                                            std::string_view name, std::int16_t shown_star,
                                                            WaitingHeroes waiting, const sim::ViewOptions& options) {
    auto state = to_turn_state(opened, name);
    if (!state) {
        return Unexpected<SaveError>{state.error()};
    }
    // Run the steps of the visit on a copy, then build the view from it.
    const sim::LeaderVisit visit = sim::open_leader_visit(*state, viewer);
    SaveFile now = opened;
    if (!steps.empty()) {
        if (const auto result = sim::run_leader_steps(*state, rules, viewer, steps, false); !result.ok()) {
            OPENMOO2_LOG_DEBUG("save", "leaders screen of empire {}: a step of {} is refused: {}", viewer, steps.size(),
                               result.message);
            return Unexpected<SaveError>{SaveError{.message = result.message}};
        }
        if (auto err = apply_turn_state(now, *state, name)) {
            return Unexpected<SaveError>{std::move(*err)};
        }
    }
    auto view = to_leaders_view(now, viewer, rules.economy, rules.leaders, name, shown_star, waiting, options);
    if (!view) {
        return view;
    }
    {
        // The damage bars, also of ships that an order of another person has taken off the map in this turn.
        const auto shown = std::make_unique<sim::TurnState>(*state);
        if (options.orders_of_others_hidden) {
            show_gone_ships(now, shown->ships, viewer);
        }
        sim::fill_fleet_details(view->fleets, *shown, rules, options.unmet_hidden);
    }
    for (std::size_t kind = 0; kind < view->rows.size(); ++kind) {
        const std::size_t posts = kind == 0 ? now.ships.size() : view->stars.size();
        for (sim::LeaderRow& row : view->rows[kind]) {
            if (row.status == kOffered) {
                row.gifts = sim::leader_gifts(*state, rules, viewer, row.record);
            }
            row.travel.reserve(posts);
            for (std::size_t post = 0; post < posts; ++post) {
                row.travel.push_back(static_cast<std::int8_t>(
                    sim::leader_travel_turns(*state, visit, viewer, row.record, static_cast<int>(post))));
            }
        }
    }
    return view;
}

namespace {

// The panel of leader `lid` for a hire popup or a notice with the leader's portrait.
sim::LeaderOfferView offer_view(sim::EconomyState& state, const sim::EconomyRules& economy_rules,
                                const sim::LeaderRules& leader_rules, int me, int lid) {
    const sim::Economy economy(state, economy_rules);
    sim::LeaderState leader_state = leader_state_of(state);
    const sim::Leaders rules_view(leader_state, leader_rules);
    sim::LeaderOfferView offer;
    offer.row = leader_row(economy, state.leaders, rules_view, leader_rules, me, lid);
    offer.kind = state.leaders.u8(lid, kKindOffset) == 0 ? 0 : 1;
    offer.treasury = static_cast<std::int32_t>(state.players.u32(me, kPlayerTreasuryOffset));
    for (int k = 0; k < 3; ++k) {
        if (const int tech = state.leaders.u8(lid, kGiftOffset + k); tech != 0) {
            offer.gifts.push_back(static_cast<std::uint8_t>(tech));
        }
    }
    // One leader brings the second stage of the empire's government, while it has the first (even numbers; 0xC768B).
    if (const int government = state.players.i8(me, static_cast<int>(kPlayerGovernmentOffset));
        lid == kGovernmentLeader && government >= 0 && government % 2 == 0) {
        offer.government = static_cast<std::uint8_t>(government + 1);
    }
    return offer;
}

}  // namespace

Expected<std::optional<sim::LeaderOfferView>, SaveError> to_leader_offer_view(const SaveFile& save,
                                                                              sim::PlayerId viewer,
                                                                              const sim::EconomyRules& economy_rules,
                                                                              const sim::LeaderRules& leader_rules,
                                                                              std::string_view name) {
    auto state = to_economy_state(save, name);
    if (!state) {
        return Unexpected<SaveError>{state.error()};
    }
    const int me = static_cast<int>(viewer);
    const int lid = state->players.i8(me, kPlayerOfferOffset);
    if (lid < 0 || lid >= kLeaderRecords || state->leaders.i8(lid, kEmployerOffset) != me) {
        OPENMOO2_LOG_TRACE("save", "no leader waits for empire {} (value {})", viewer, lid);
        return std::optional<sim::LeaderOfferView>{};
    }
    sim::LeaderOfferView offer = offer_view(*state, economy_rules, leader_rules, me, lid);
    if (offer.row.no_place) {  // nothing to ask; the turn frees the leader (#2117)
        OPENMOO2_LOG_DEBUG("save", "empire {}: no place for leader {}, not asked", viewer, lid);
        return std::optional<sim::LeaderOfferView>{};
    }
    OPENMOO2_LOG_TRACE("save", "leader {} waits for the answer of empire {}", lid, viewer);
    return std::optional<sim::LeaderOfferView>{std::move(offer)};
}

Expected<sim::LeaderGifts, SaveError> to_leader_gifts(const SaveFile& save, sim::PlayerId viewer, int leader,
                                                      const sim::TurnRules& rules, std::string_view name) {
    auto state = to_turn_state(save, name);
    if (!state) {
        return Unexpected<SaveError>{state.error()};
    }
    return sim::leader_gifts(*state, rules, viewer, leader);
}

Expected<sim::LeaderOfferView, SaveError> to_leader_notice_view(const SaveFile& save, sim::PlayerId viewer, int leader,
                                                                const sim::EconomyRules& economy_rules,
                                                                const sim::LeaderRules& leader_rules,
                                                                std::string_view name) {
    auto state = to_economy_state(save, name);
    if (!state) {
        return Unexpected<SaveError>{state.error()};
    }
    if (leader < 0 || leader >= kLeaderRecords) {
        return Unexpected<SaveError>{SaveError{
            .code = SaveErrorCode::unknown_field,
            .file = std::string{name},
            .message = std::format("{}: leader {} is not a record (0..{})", name, leader, kLeaderRecords - 1)}};
    }
    return offer_view(*state, economy_rules, leader_rules, static_cast<int>(viewer), leader);
}

}  // namespace openmoo2::save
