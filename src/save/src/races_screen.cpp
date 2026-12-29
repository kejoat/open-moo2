// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The races screen, the audience, the race report and the system pickers, read from a save; command previews.
#include "openmoo2/save/races_screen.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/espionage.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint8_t kSpyCount = 0x3F;       // of a byte at kPlayerSpiesOffset; the other two bits are the mode
constexpr std::size_t kStarKindOffset = 0x16;  // star kind (spectral class)
constexpr std::uint8_t kStarKindBrown = 5;
constexpr std::uint8_t kStarKindBlackHole = 6;
constexpr std::int8_t kDotBlackHole = 9;  // the cross picture of a kind 6 star (an index of the picker's table)

// The signed 16-bit entry of an empire in an array of a player record.
std::int16_t s16_at(const Player& p, std::size_t array, std::size_t empire) {
    return static_cast<std::int16_t>(sim::empire_u16(p.raw, array, empire));
}

}  // namespace

Expected<sim::RacesView, SaveError> to_races_view(const SaveFile& save, sim::PlayerId viewer,
                                                  const sim::EconomyRules& economy, const sim::ResearchRules& research,
                                                  const sim::DiplomacyRules& diplomacy,
                                                  const sim::EspionageRules& espionage, std::string_view name) {
    auto turn = to_turn_state(save, name);
    if (!turn) {
        return Unexpected<SaveError>{turn.error()};
    }
    const std::size_t count = std::min<std::size_t>(save.player_count, save.players.size());
    sim::RacesView view;
    view.viewer = viewer;
    if (viewer >= count) {
        return view;
    }
    const Player& me = save.players[viewer];
    view.viewer_race = me.raw[kPlayerRaceOffset];
    view.spies_home = sim::empire_u8(me.raw, kPlayerSpiesOffset, viewer) & kSpyCount;
    view.difficulty = static_cast<std::uint8_t>(turn->difficulty);

    // The list: the met empires in empire order (first pass), then the eliminated ones and, for a viewer that sees
    // everything (the lore skill or the race pick), every other empire (docs/re/diplomacy-screen.md "Which empires are
    // listed").
    const bool sees_all = sim::empire_sees_all(me.raw);
    view.sees_all = sees_all;
    std::vector<std::size_t> listed;
    for (std::size_t o = 0; o < count; ++o) {
        if (o != viewer && save.players[o].raw[kPlayerEliminatedOffset] == 0 &&
            sim::empire_u8(me.raw, kPlayerContactOffset, o) != 0) {
            listed.push_back(o);
        }
    }
    for (std::size_t o = 0; o < count; ++o) {
        if (o != viewer && (sees_all || save.players[o].raw[kPlayerEliminatedOffset] != 0) &&
            std::ranges::find(listed, o) == listed.end()) {
            listed.push_back(o);
        }
    }
    for (const std::size_t o : listed) {
        const Player& other = save.players[o];
        sim::RaceRow row;
        row.empire = static_cast<std::uint8_t>(o);
        row.race = other.raw[kPlayerRaceOffset];
        row.colour = other.raw[kPlayerColourOffset];
        row.eliminated = other.raw[kPlayerEliminatedOffset] != 0;
        row.contact = sim::empire_u8(me.raw, kPlayerContactOffset, o) != 0;
        row.leader = other.leader;
        row.attitude = static_cast<std::int8_t>(sim::empire_u8(me.raw, kPlayerAttitudeOffset, o));
        row.treaty = sim::empire_u8(me.raw, kPlayerTreatyOffset, o);
        row.trade = sim::empire_u8(me.raw, kPlayerTradeFlagOffset, o) != 0;
        row.trade_bc = s16_at(me, kPlayerTradeBcOffset, o);
        row.research = sim::empire_u8(me.raw, kPlayerResearchFlagOffset, o) != 0;
        row.research_rp = s16_at(me, kPlayerResearchRpOffset, o);
        row.tribute_paid = s16_at(me, kPlayerTributeOffset, o);
        row.tribute_taken = s16_at(other, kPlayerTributeOffset, viewer);
        row.spies = sim::empire_u8(me.raw, kPlayerSpiesOffset, o) & kSpyCount;
        row.spy_mode = sim::empire_u8(me.raw, kPlayerSpiesOffset, o) >> 6;
        row.ignored = sim::empire_mask_has(me.raw, kPlayerIgnoreMaskOffset, o);
        view.rows.push_back(std::move(row));
    }

    // The viewer's spy values (the bottom right line): the espionage port's attack and defence value.
    sim::EspionageState state;
    state.dip.core.players = turn->players;
    state.dip.core.num_players = turn->num_players;
    state.leaders = turn->leaders;
    state.blackout = [&turn](int leader) { return sim::leader_at_blackout(turn->leaders, turn->events, leader); };
    sim::Espionage esp(state, espionage, diplomacy, research, economy);
    std::int64_t attack = 0;
    std::int64_t defence = 0;
    if (esp.skills_of(static_cast<int>(viewer), attack, defence)) {
        view.spy_attack = static_cast<std::int16_t>(attack);
        view.spy_defence = static_cast<std::int16_t>(defence);
    }
    OPENMOO2_LOG_TRACE("save", "races view of empire {}: {} empires listed, sees all {}, spies {}/{}", viewer,
                       view.rows.size(), view.sees_all, view.spy_attack, view.spy_defence);
    return view;
}

Expected<sim::AudienceView, SaveError> to_audience_view(const SaveFile& save, sim::PlayerId viewer, std::size_t other,
                                                        const sim::TurnRules& rules, std::string_view name,
                                                        const sim::ViewOptions& options) {
    auto turn = to_turn_state(save, name);
    if (!turn) {
        return Unexpected<SaveError>{turn.error()};
    }
    const std::size_t count = std::min<std::size_t>(save.player_count, save.players.size());
    sim::AudienceView view;
    {
        // The scene draws its music, picks the greeting's wording, builds the exchange lists (one draw, only with the
        // full menu of a computer player) and picks once more: the last pick stays on screen (captured). This view only
        // looks ahead at the generator; the draws themselves are the command `TalkScene` (#411, #458).
        const bool lists = sim::audience_builds_lists(*turn, viewer, static_cast<int>(other));
        sim::Rng opening = turn->rng;
        opening.set_log(nullptr);
        view.hostile_theme = sim::draw_hostile_theme(opening);
        for (int k = 0; k < (lists ? 2 : 1); ++k) {
            (void)opening.next_raw();
        }
        view.greeting_wording = opening.seed();
    }
    if (viewer >= count || other >= count || other == viewer) {
        return view;
    }
    // Names and pictures, then which menu entries may be used.
    const Player& me = save.players[viewer];
    const Player& them = save.players[other];
    view.viewer = static_cast<std::uint8_t>(viewer);
    view.empire = static_cast<std::uint8_t>(other);
    view.race = them.raw[kPlayerRaceOffset];
    view.colour = them.raw[kPlayerColourOffset];
    view.race_name = them.race;
    view.leader = them.leader;
    view.viewer_race_name = me.race;
    view.viewer_leader = me.leader;

    sim::DiplomacyState state;
    state.core.players = turn->players;
    state.core.num_players = turn->num_players;
    state.core.options.stardate_x10 = turn->stardate;  // a campaign's lock on the treaty asks for it (#1720)
    sim::Diplomacy dip(state, rules.diplomacy, rules.research);
    const int a = static_cast<int>(viewer);
    const int b = static_cast<int>(other);
    const std::uint8_t treaty = sim::empire_u8(me.raw, kPlayerTreatyOffset, other);
    view.refusal_message = static_cast<std::uint8_t>(0x7E + (treaty < 4 ? 1 : 0));
    view.talks = sim::empire_talks(*turn, viewer, b);
    view.dislikes = static_cast<std::int8_t>(sim::empire_u8(me.raw, kPlayerAttitudeOffset, other)) < -12;

    // The usable entries (the original's flag routine): treaty proposals when any of the five kinds may change the
    // treaty; break when a treaty, trade, research or tribute exists; demand, gift and declare war stay usable unless a
    // war runs; the tech swap needs techs to give and to get; surrender needs a viewer that votes for nobody and an
    // other empire that does not vote for the viewer (the council-free test); good bye always.
    auto& e = view.enabled;
    const bool war_running = treaty >= 4;
    bool propose = false;
    for (const int kind : {1, 2, 3, 7, 8}) {
        propose = propose || dip.can_change_treaty(a, b, kind) != 0;
    }
    e[static_cast<std::size_t>(sim::AudienceEntry::propose_treaty)] = propose;
    constexpr std::array<int, 5> kTreatyKinds{7, 8, 3, 1, 2};  // the submenu's order
    for (std::size_t k = 0; k < kTreatyKinds.size(); ++k) {
        view.treaty_enabled[k] = dip.can_change_treaty(a, b, kTreatyKinds[k]) != 0;
    }
    view.break_enabled = {sim::empire_u8(me.raw, kPlayerTradeFlagOffset, other) == 1,
                          sim::empire_u8(me.raw, kPlayerResearchFlagOffset, other) == 1,
                          s16_at(me, kPlayerTributeOffset, other) > 0, treaty == 1, treaty == 2};
    e[static_cast<std::size_t>(sim::AudienceEntry::break_treaty)] =
        sim::empire_u8(me.raw, kPlayerTradeFlagOffset, other) == 1 ||
        sim::empire_u8(me.raw, kPlayerResearchFlagOffset, other) == 1 || s16_at(me, kPlayerTributeOffset, other) > 0 ||
        treaty == 1 || treaty == 2;
    e[static_cast<std::size_t>(sim::AudienceEntry::demand)] = !war_running;
    e[static_cast<std::size_t>(sim::AudienceEntry::offer_gift)] = true;

    e[static_cast<std::size_t>(sim::AudienceEntry::declare_war)] = !war_running;
    const auto vote_me = static_cast<std::int8_t>(me.raw[kPlayerCouncilVoteOffset]);
    const auto vote_them = static_cast<std::int8_t>(them.raw[kPlayerCouncilVoteOffset]);
    e[static_cast<std::size_t>(sim::AudienceEntry::surrender)] = vote_me == -1 && vote_them != static_cast<int>(viewer);
    e[static_cast<std::size_t>(sim::AudienceEntry::good_bye)] = true;
    if (options.orders_of_others_hidden) {
        show_gone_ships(save, turn->ships, viewer);  // the demand to remove a fleet counts them (#1617)
    }
    view.offers = sim::audience_offers(*turn, rules, viewer, static_cast<int>(other), options.orders_of_others_hidden);
    // The tech exchange is usable without a war while the exchange lists built when the audience opened are not empty
    // (0x17847).
    e[static_cast<std::size_t>(sim::AudienceEntry::exchange_tech)] = !war_running && !view.offers.exchange.empty();
    for (std::size_t k = 0; k < count; ++k) {
        view.empire_names.push_back(save.players[k].leader);
    }
    if (me.raw[kPlayerRestrictedPickOffset] == 1 || them.raw[kPlayerRestrictedPickOffset] == 1) {
        // The restricted menu (an empire with the race pick +0x8B2 talks): peace treaty only while a war runs, declare
        // war only while none runs, surrender as above, good bye.
        view.entry_count = 4;
        view.messages = sim::kRestrictedMenuMessages;
        const bool surrender = e[static_cast<std::size_t>(sim::AudienceEntry::surrender)];
        e = {war_running, !war_running, surrender, true, false, false, false, false};
    }
    OPENMOO2_LOG_TRACE("save", "audience of empire {} with {}: treaty {}, talks {}, dislikes {}, {} entries", viewer,
                       other, treaty, view.talks, view.dislikes, view.entry_count);
    return view;
}

Expected<sim::ReportView, SaveError> to_report_view(const SaveFile& save, std::size_t empire, std::string_view name) {
    const std::size_t count = std::min<std::size_t>(save.player_count, save.players.size());
    sim::ReportView view;
    if (empire >= count) {
        return view;
    }
    const Player& p = save.players[empire];
    view.empire = static_cast<std::uint8_t>(empire);
    view.race = p.raw[kPlayerRaceOffset];
    view.colour = p.raw[kPlayerColourOffset];
    view.leader = p.leader;
    view.objective = p.raw[kPlayerObjectiveOffset];
    if (auto turn = to_turn_state(save, name)) {
        for (int tab = 0; tab < sim::kReportTabs; ++tab) {
            view.tabs[static_cast<std::size_t>(tab)] = sim::report_tab(turn->players, static_cast<int>(empire), tab);
        }
        if (turn->current_player >= 0 && static_cast<std::size_t>(turn->current_player) < count) {
            const auto viewer = static_cast<std::size_t>(turn->current_player);
            if (viewer != empire) {  // its spies at the viewer; an empire's own entry holds those at home
                view.active_spies = sim::empire_u8(p.raw, kPlayerSpiesOffset, viewer) & kSpyCount;
            }
            for (int app = 0; app < 204; ++app) {
                view.viewer_knows[static_cast<std::size_t>(app)] =
                    turn->players.u8(turn->current_player, sim::kReportAppState + app) == 3;
            }
        }
    }
    // Who the empire is allied or at war with.
    view.personality = p.raw[kPlayerPersonalityOffset];
    for (std::size_t j = 0; j < count; ++j) {
        if (j == empire || save.players[j].raw[kPlayerEliminatedOffset] != 0) {
            continue;
        }
        const std::uint8_t treaty = sim::empire_u8(p.raw, kPlayerTreatyOffset, j);
        if (treaty == 2) {
            view.allies.push_back(save.players[j].race);
        } else if (treaty >= 4) {
            view.wars.push_back(save.players[j].race);
        }
    }
    OPENMOO2_LOG_TRACE("save", "report of empire {}: {} spies at the viewer, {} allies, {} wars", empire,
                       view.active_spies, view.allies.size(), view.wars.size());
    return view;
}

std::int8_t picker_dot_colour(std::uint8_t star_kind, bool holder_shown, std::uint8_t holder_colour,
                              bool brown_too) noexcept {
    // The cross takes the holder's colour of the star mark the game recomputes from the colonies: the same owner the
    // galaxy map names in colour (an empire the viewer has not met leaves the star white); a star of kind 5 is always
    // white and one of kind 6 has a picture of its own (docs/re/diplomacy-actions.md "The map picker").
    if (star_kind == kStarKindBlackHole) {
        return kDotBlackHole;
    }
    if ((star_kind != kStarKindBrown || brown_too) && holder_shown) {
        return static_cast<std::int8_t>(sim::colour_picture(sim::empire_colour(holder_colour)));
    }
    return -1;
}

std::optional<SaveError> add_system_offers(sim::AudienceView& view, const SaveFile& save, const sim::TurnRules& rules,
                                           std::string_view name, const sim::ViewOptions& options) {
    auto turn = to_turn_state(save, name);
    if (!turn) {
        return turn.error();
    }
    view.star_names.clear();
    for (const Star& star : save.stars) {
        view.star_names.push_back(star.name);
    }
    view.star_dots.clear();
    if (const auto state = to_game_state(save, name); state && state->galaxy.width > 0 && state->galaxy.height > 0) {
        const sim::GalaxyView marks = sim::galaxy_view(*state, static_cast<sim::PlayerId>(view.viewer), options);
        // The picker's box: 180 x 110 pixels from (9, 170) for the whole galaxy (verified on one galaxy, 36 stars).
        const auto block = read_galaxy_block(save, name);
        const std::int32_t scale = block ? std::max<std::int32_t>(block->whole_galaxy_scale, 1) : 1;
        for (std::size_t k = 0; k < save.stars.size() && k < save.star_count; ++k) {
            const Star& star = save.stars[k];
            sim::AudienceStarDot dot;
            dot.x = static_cast<std::int16_t>(9 + star.x * 180 / state->galaxy.width);
            dot.y = static_cast<std::int16_t>(170 + star.y * 110 / state->galaxy.height);
            dot.field_x = static_cast<std::int16_t>(9 + (star.x * 1000 / scale) * 10 / (506000 / 180 + 1) - 2);
            dot.field_y = static_cast<std::int16_t>(170 + (star.y * 1000 / scale) * 10 / (400000 / 110 + 1) - 2);
            const bool shown = k < marks.stars.size() && marks.stars[k].name_tone == sim::NameTone::owner;
            dot.colour =
                picker_dot_colour(star.raw[kStarKindOffset], shown,
                                  shown ? marks.stars[k].owner_colour : std::uint8_t{0}, options.owners_at_brown_stars);
            view.star_dots.push_back(dot);
        }
    }
    view.offers.demand_systems.clear();
    view.offers.gift_systems.clear();
    if (view.empire == view.viewer || view.empire >= static_cast<std::size_t>(turn->num_players)) {
        return std::nullopt;
    }
    const bool war = sim::empire_u8(save.players[view.viewer].raw, kPlayerTreatyOffset, view.empire) >= 4;
    for (const int s : sim::systems_to_hand_over(*turn, rules, view.empire, view.viewer)) {
        view.offers.demand_systems.push_back(static_cast<std::uint8_t>(s));
    }
    for (const int s : sim::systems_to_hand_over(*turn, rules, view.viewer, view.empire)) {
        view.offers.gift_systems.push_back(static_cast<std::uint8_t>(s));
    }
    OPENMOO2_LOG_TRACE("save", "systems of empires {} and {}: {} to demand, {} to give", view.viewer, view.empire,
                       view.offers.demand_systems.size(), view.offers.gift_systems.size());
    view.offers.demand[7] = !war && !view.offers.demand_systems.empty();
    view.offers.gift[3] = !view.offers.gift_systems.empty();
    return std::nullopt;
}

Expected<sim::CommandResult, SaveError> preview_command(const SaveFile& save, const sim::TurnRules& rules,
                                                        const sim::Command& command, std::string_view name) {
    const log::Mark mark{"[preview, nothing is changed] "};
    auto state = to_turn_state(save, name);
    if (!state) {
        return Unexpected<SaveError>{state.error()};
    }
    state->movement_shell.nebulae_asked = true;  // only the answer counts, not the trips of this copy
    return sim::apply_command(*state, rules, command);
}

}  // namespace openmoo2::save
