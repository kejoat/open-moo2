// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The turn loop (turn.hpp). In this order: the table of the 51 steps, the shells that lend the loop's tables to the
// port of an area (`with_<area>`), the steps with a body of their own, the battles (step 25), run_turn() with its
// switch, and the entry points that run single routines for an order of the player.
#include "openmoo2/sim/turn.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "command_support.hpp"
#include "diplomacy_galaxy.hpp"
#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "openmoo2/sim/fleet_orders.hpp"
#include "openmoo2/sim/log_words.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "turn_campaign.hpp"
#include "turn_leaders.hpp"

namespace openmoo2::sim {
namespace {

using K = StepKind;

// Fields of the player record, then of the star record.
constexpr int kElim = 0x24;  // not 0: eliminated
constexpr int kCtl = 0x28;   // who plays: kHumanCtl or a computer player
constexpr int kHumanCtl = 100;
constexpr int kTreasury = 0x32;
constexpr int kNetIncome = 0xB2;
constexpr int kKnownCost = 0x224;
constexpr int kStarMarkOwner = 0x14;
constexpr int kStarHandover = 0x67;

// Number, name, how much of it is ported, and what it does or leaves out.
const std::array<StepInfo, kTurnStepCount> kSteps = {{
    {1, "screen_callback_assign", K::ui_only, "installs the progress callback"},
    {2, "turn_progress_slices", K::ui_only, "the message queue's places per living empire: save/message_queue.hpp"},
    {3, "fn_invader_turn", K::ported, "income, buying, attack test and wave of the invaders (#192)"},
    {4, "player_picks_restore", K::ported, "race picks changed with tech #62 come into use (#172)"},
    {5, "ai_compute_data", K::ported,
     "the data pass tables, the planet worth tables, the ship strengths, the fleet planner's tables and the empire "
     "ratings (100 draws) are ported (#192); stars given up in a battle change hands"},
    {6, "diplomacy_pending_actions", K::ported, ""},
    {7, "diplomacy_war_memory_update", K::ported, "war targets of the computer empires at the humans (#172)"},
    {8, "diplomacy_turn_begin", K::ported, ""},
    {9, "diplomacy_ai_planner_pass", K::ported, ""},
    {10, "diplomacy_attitude_drift", K::ported, ""},
    {11, "ai_leader_turn", K::ported, "offers, rescues and the per-AI assignment of idle leaders (#211)"},
    {12, "ai_empire_needs", K::ported,
     "needs pass (#140) on the ship strengths of step 5 (hook ai_ship_strengths overrides)"},
    {13, "ai_colony_planner_pass", K::partial,
     "colony planners (#140), the empire building planner with its ship design draws and the late refit of a waiting "
     "ship (after stardate 3503.5; no recorded turn is late enough to compare it)"},
    {14, "ai_fleet_pass", K::ported,
     "AI fleet planner (missions, colony ships, defence, transports) and monsters (#192)"},
    {15, "ai_colonise_pass", K::ported, "colony bases and colony ships settle free planets (#141)"},
    {16, "ai_research_pass", K::partial, "target choice and the rating draws before it (hook ai_ratings overrides)"},
    {17, "ships_remove_dead", K::ported, "frees the ships in mode 7 and 8, last first (#141)"},
    {18, "reports_clear", K::partial,
     "the empire flags are cleared; the report queue and the colonize-check flags are not"},
    {19, "treaty_values_step", K::ported,
     "treaty trade and research values grow toward their targets (hypothesis, no recorded treaty); the citizen "
     "counters +0x5A2 and +0x5C4 are recounted (verified)"},
    {20, "fleet_movement_pass", K::ported, "movement pass (#139)"},
    {21, "spy_turn", K::ported, ""},
    {22, "turn_colony_step", K::partial,
     "growth, integration, production with the building routine, the queue closing, repeated buildings and the "
     "automatic builder; an empty colony's lost buildings are effects"},
    {23, "absorb_pass", K::ported, "star hand-over marks and absorption are effects"},
    {24, "frame_stack_pop", K::ui_only, "no game effect"},
    {25, "turn_battle_search", K::partial,
     "battles (#187): targets, the auto-resolve battle on the campaign tables, the tactical battle (AUTO), the attack "
     "on a beaten colony, retreats, discoveries; the human's choices are hooks; the bombardment with Tactical Combat "
     "on, network games and eliminations are not ported"},
    {26, "random_event_step", K::ported,
     "with the technology picker, the fleet picker (its draw and the arrivals) and the maximum population (#210)"},
    {27, "leader_crew_training_step", K::ported, "crew experience of the empire's ships (#141)"},
    {28, "event_turn_effects", K::ported,
     "the effects run where the original calls them: technology gain with the design update, research completion, "
     "colony recalculation, queue item, relations, lost leader and ship, colony damage, monster arrival, colony death "
     "and the ship lost in flight (#210)"},
    {29, "supply_recall_pass", K::ported, "recall of ships beyond supply range (#139)"},
    {30, "econ_colony_pass", K::ported, "first pass"},
    {31, "turn_player_economy_step", K::partial,
     "treasury income, known-tech cost, research check with the design update inside every gain (the AI design "
     "draws), the cleared new-ship flags of the computer empires, the deficit sale (0xEE0B0) and the empire sums"},
    {32, "star_blockade_pass", K::ported, "blockade marks of the stars and the attitude a blockade costs (#192)"},
    {33, "pop_transports_step", K::ported, "pops on their way between colonies; the report is an effect (#225)"},
    {34, "econ_colony_pass", K::ported, "second pass"},
    {35, "ship_slots_reserve", K::ported, "owner bytes of the free ship slots (#141)"},
    {36, "leader_experience_pass", K::ported, ""},
    {37, "leader_timers", K::ported, ""},
    {38, "colony_ground_pass", K::ported, "risings of conquered pops; the report is an effect (#192)"},
    {39, "ships_drive_upgrade", K::ported, "ships in orbit take the best drive, repairs at own colonies (#192)"},
    {40, "star_controller_pass", K::ported,
     "star controller bytes, base refunds and the free colony slot reservation (#141)"},
    {41, "contact_recalc", K::ported,
     "contacts rebuilt from the colonies and the ranges, then the loss of contacts (#141)"},
    {42, "diplomacy_first_contact", K::ported, "first meeting and new contacts of the human empires"},
    {43, "star_hold_mask_update", K::ported, "an empire alone at a star loses its hold mark (#192)"},
    {44, "diplomacy_ai_messages", K::ported, ""},
    {45, "diplomacy_turn_end", K::ported, ""},
    {46, "council_trigger", K::partial, "the human's vote and answer are a hook (council_vote)"},
    {47, "leader_offer_roll", K::ported, "one roll per empire, empire 0 first"},
    {48, "event_messages", K::ported,
     "the summary's records of the running events; the 1 April one is the front end's"},
    {49, "leader_stranded_marks", K::ported, "looks for leaders at marked stars and changes nothing (#172)"},
    {50, "history_record", K::ported, "graph arrays, scales and the turn number of the history block"},
    {51, "mouse_field_table_set", K::ui_only, "UI only"},
}};

// Swaps tables between the loop and a port; at the end of the scope they are swapped back.
class Lend {
public:
    Lend() = default;
    Lend(const Lend&) = delete;
    Lend& operator=(const Lend&) = delete;
    ~Lend() {
        for (auto& [a, b] : swaps_) {
            std::swap(*a, *b);
        }
    }
    // The port shell's table takes the loop's table for the scope of the step.
    void table(RecordTable& shell, RecordTable& mine) {
        std::swap(shell, mine);
        swaps_.emplace_back(&shell, &mine);
    }

private:
    std::vector<std::pair<RecordTable*, RecordTable*>> swaps_;
};

// The ranges n of the draws rnd(n) from `first` on, for the log: they are compared with a recording of the original.
std::string draw_ranges(const std::vector<Draw>& draws, std::size_t first) {
    std::vector<std::uint32_t> ranges;
    for (std::size_t k = first; k < draws.size(); ++k) {
        ranges.push_back(draws[k].n);
    }
    return joined(ranges);
}

// What every step gets: the state, the rules, the hooks, the report, and the number of the running step.
struct Ctx {
    TurnState& ts;
    const TurnRules& r;
    const TurnHooks& hooks;
    TurnReport& rep;
    int step = 0;
    std::vector<std::string> failures{};

    // Stops the turn after this step: a port met a case the original would not have got out of.
    void fail(const char* port, const char* what) {
        rep.ok = false;
        rep.error = "step " + std::to_string(step) + " (" + kSteps[static_cast<std::size_t>(step - 1)].label +
                    "): " + port + ": " + what;
        OPENMOO2_LOG_ERROR("sim", "turn {}: {}", turn_text(ts.stardate), rep.error);
    }
    // Lists something a step did besides changing the tables. The log names the numbers: a kind, then its values.
    void effect(const char* source, std::vector<std::int64_t> v) {
        OPENMOO2_LOG_TRACE("sim", "turn {} step {}: effect {} [{}]", turn_text(ts.stardate), step, source, joined(v));
        ts.effects.push_back({step, source, std::move(v)});
    }
    // Something the map of a campaign or the record of an empire counts (map_counts.hpp, empire_record.hpp).
    // `planet`: of a colony; `fought`: a ship was lost in a battle or after one, not caught without any.
    void count(MapCountKind kind, int who, int whom = -1, int detail = -1, int planet = -1, bool fought = true) {
        // Battles and events run while the economy shell has the tables.
        const EmpireLayout& lay = layout_of(ts.players.count() > 0 ? ts.players : ts.economy_shell.players);
        if (ts.counts_for_campaign && (lay.empire(who) || lay.empire(whom))) {
            effect(kMapCountEffect, {static_cast<std::int64_t>(kind), who, whom, detail, planet, fought ? 1 : 0});
        }
    }
    // A record of the turn summary for one empire, or for all.
    void message(int empire, const Message& m) {
        OPENMOO2_LOG_DEBUG("sim", "turn {} step {}: message for empire {}: {}", turn_text(ts.stardate), step, empire,
                           message_words(m));
        push_message(ts, empire, m);
    }
    void message_all(const Message& m) {
        for (int e = ts.num_players - 1; e >= 0; --e) {
            message(e, m);
        }
    }
};

bool eliminated(const TurnState& ts, int p) {
    return ts.players.u8(p, kElim) != 0;
}
bool is_ai(const TurnState& ts, int p) {
    return ts.players.u8(p, kCtl) != kHumanCtl;
}

// Scalars every shell shares, set before each step (the ports may change counts only through effects).
void sync_shells(TurnState& ts) {
    update_flux_state(ts);
    ts.options.difficulty = ts.difficulty;
    ts.options.stardate_x10 = ts.stardate;
    auto set_research = [&ts](ResearchState& r) {
        r.num_players = ts.num_players;
        r.options = ts.options;
    };
    set_research(ts.research_shell);
    set_research(ts.diplomacy.core);
    set_research(ts.espionage.dip.core);
    ts.diplomacy.galaxy_size = ts.galaxy_size;
    ts.espionage.dip.galaxy_size = ts.galaxy_size;
    ts.espionage.dip.mode = ts.diplomacy.mode;
    ts.espionage.dip.flux_state = ts.diplomacy.flux_state;
    ts.espionage.dip.hooks = ts.diplomacy.hooks;
    ts.espionage.colony_count = ts.num_colonies;
    ts.economy_shell.num_colonies = ts.num_colonies;
    ts.economy_shell.num_players = ts.num_players;
    ts.economy_shell.num_ships = ts.num_ships;
    ts.economy_shell.difficulty = ts.difficulty;
    ts.leader_state.num_players = ts.num_players;
    ts.leader_state.num_stars = ts.num_stars;
    ts.leader_state.stardate = ts.stardate;
    EventWorld& ev = ts.event_world;
    ev.num_players = ts.num_players;
    ev.num_colonies = ts.num_colonies;
    ev.num_ships = ts.num_ships;
    ev.num_stars = ts.num_stars;
    ev.stardate = ts.stardate;
    ev.difficulty = ts.difficulty;
    ev.several_people = ts.game_mode == kHotseatMode;
    CouncilState& co = ts.council;
    co.num_players = ts.num_players;
    co.difficulty = ts.difficulty;
    co.stardate = ts.stardate;
    co.star_count = ts.num_stars;
    co.galaxy_size = ts.galaxy_size;
    co.mode = ts.game_mode;
    co.dip_mode = ts.diplomacy.mode;
}

// Generator hand-over: the shell draws from a copy, the result goes back (the log pointer travels with the copy).
class Stream {
public:
    Stream(TurnState& ts, Rng& shell) : ts_(ts), shell_(shell) { shell_ = ts_.rng; }
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
    ~Stream() {
        ts_.rng = shell_;
        shell_.set_log(nullptr);
    }

private:
    TurnState& ts_;
    Rng& shell_;
};

// ---- the shells ----
// Each lends the loop's tables and generator to the port of one area, runs `fn` on the port, takes everything back and
// moves the port's effects and messages into the turn. A port that calls another area hands the tables back for it.

// ---- diplomacy ----
// The colony of `b` a fleet of `a` threatens (0xDBCC8): needs the AI's fleet tables (defined after the shells).
std::optional<NearColony> near_colony(Ctx& c, int a, int b);
// A technology gain and a lost building with everything the original runs inside them (defined after the shells).
void gain_technology(Ctx& c, int player, int tech);
void with_fleets(Ctx& c, const std::function<void(AiFleets&, ColonyLoss&)>& fn);

template <class Fn>
void with_diplomacy(Ctx& c, Fn fn) {
    TurnState& ts = c.ts;
    Lend lend;
    const DiplomacyHooks saved = ts.diplomacy.hooks;
    set_galaxy_lookups(ts.diplomacy.hooks, ts, c.r);
    if (!ts.diplomacy.hooks.near_colony) {
        ts.diplomacy.hooks.near_colony = [&c](int a, int b) { return near_colony(c, a, b); };
    }
    ts.diplomacy.hooks.gain_tech = [&c, &ts, &saved](int empire, int tech) {
        // The other ports need the tables, the generator and the hooks of the loop back for it.
        const DiplomacyHooks mine = ts.diplomacy.hooks;
        ts.diplomacy.hooks = saved;
        ts.rng = ts.diplomacy.core.rng;
        std::swap(ts.diplomacy.core.players, ts.players);
        gain_technology(c, empire, tech);
        std::swap(ts.diplomacy.core.players, ts.players);
        ts.diplomacy.core.rng = ts.rng;
        ts.diplomacy.hooks = mine;
    };
    lend.table(ts.diplomacy.core.players, ts.players);
    ts.diplomacy.hooks.store_offers = true;
    ts.diplomacy.hooks.surrender = [&c, &ts](int empire, int to) {
        constexpr int kNewsSlot = 34;  // event slot: empire, state 1 (news), the new master
        std::swap(ts.council.players, ts.diplomacy.core.players);
        Council(ts.council, c.r.council).surrender(empire, to);
        std::swap(ts.council.players, ts.diplomacy.core.players);
        ts.events.w8(kNewsSlot, 0, empire);
        ts.events.w8(kNewsSlot, 1, 1);
        ts.events.w16(kNewsSlot, 3, to);
    };
    ts.diplomacy.peace_talks.clear();
    Stream stream(ts, ts.diplomacy.core.rng);
    Diplomacy d(ts.diplomacy, c.r.diplomacy, c.r.research);
    fn(d);
    if (d.failed()) {
        c.fail("diplomacy", "a research call the original would not leave");
    }
    for (const auto& e : ts.diplomacy.effects) {
        c.effect("diplomacy", {static_cast<std::int64_t>(e.kind), e.a, e.b});
    }
    ts.diplomacy.effects.clear();
    ts.diplomacy.hooks = saved;
    for (const auto& [empire, m] : ts.diplomacy.messages) {
        c.message(empire, m);
    }
    ts.diplomacy.messages.clear();
}

// The losses of a retreat as a record (star, reason, ships and leaders lost) and the news of the special 11.
void movement_message(Ctx& c, const MovementEffect& e) {
    if (e.kind == MovementEffectKind::special_star && !e.v.empty()) {  // 0x233B8: the first ship at such a star
        constexpr int kNewsSlot = 32;                                  // event slot: empire, state 1 (news)
        c.ts.events.w8(kNewsSlot, 0, static_cast<int>(e.v[0]));
        c.ts.events.w8(kNewsSlot, 1, 1);
    }
    // 0xE71BF: an invader ship that leaves a star after the battles is home again and can be sent once more.
    if (e.kind == MovementEffectKind::monster_left && !e.v.empty()) {
        invader_ship_home(c.ts.invaders, static_cast<int>(e.v[0]));
    }
    if (e.kind == MovementEffectKind::owner_left && !e.v.empty() &&
        !c.hooks.battles_alone) {  // a roaming monster went away by itself
        monster_event(c.ts.events, layout_of(c.ts.players), static_cast<int>(e.v[0]), -1, -1,
                      c.r.events.fix_monster_news ? -1 : kNoMonsterFix);
    }
    if (e.kind == MovementEffectKind::message && e.v.size() == 5) {
        c.message(e.v[0],
                  make_message(MessageKind::retreat_losses).b(2, e.v[1]).b(3, e.v[2]).w(4, e.v[3]).b(6, e.v[4]));
    }
}

// ---- espionage ----
// The spies' deeds also go into the reports of the turn (spy_reports) and the turn summary.
template <class Fn>
void with_espionage(Ctx& c, Fn fn) {
    TurnState& ts = c.ts;
    Lend lend;
    lend.table(ts.espionage.dip.core.players, ts.players);
    lend.table(ts.espionage.leaders, ts.leaders);
    lend.table(ts.espionage.colonies, ts.colonies);
    Stream stream(ts, ts.espionage.dip.core.rng);
    EspionageState& st = ts.espionage;
    const auto hand_back = [&ts, &st](const auto& call) {
        const auto swap = [&ts, &st] {
            std::swap(st.dip.core.players, ts.players);
            std::swap(st.leaders, ts.leaders);
            std::swap(st.colonies, ts.colonies);
        };
        swap();
        ts.rng = st.dip.core.rng;
        call();
        st.dip.core.rng = ts.rng;
        swap();
    };
    st.gain_tech = [&c, hand_back](int empire, int tech) {
        hand_back([&c, empire, tech] { gain_technology(c, empire, tech); });
    };
    st.destroy_building = [&c, hand_back](int colony, int building) {
        hand_back([&c, colony, building] {
            with_fleets(c, [colony, building](AiFleets&, ColonyLoss& loss) { loss.remove_building(colony, building); });
        });
    };
    st.blackout = [&ts, &st](int leader) { return leader_at_blackout(st.leaders, ts.events, leader); };
    Espionage e(st, c.r.espionage, c.r.diplomacy, c.r.research, c.r.economy);
    fn(e);
    st.blackout = nullptr;
    st.gain_tech = nullptr;
    st.destroy_building = nullptr;
    if (e.failed()) {
        c.fail("espionage", "a research call the original would not leave");
    }
    int sabotaged = -1;  // the colony the reports that follow are about
    for (const auto& fx : ts.espionage.effects) {
        if (fx.kind == EspEffectKind::destroy_building) {
            sabotaged = static_cast<int>(fx.v[0]);
        }
        std::vector<std::int64_t> row{static_cast<std::int64_t>(fx.kind)};
        row.insert(row.end(), fx.v.begin(), fx.v.end());
        c.effect("espionage", std::move(row));
        if (fx.kind == EspEffectKind::news && ts.spy_reports.size() < spy_report_slots(ts.players)) {  // 0xFD846
            auto& record = ts.spy_reports.emplace_back();
            for (std::size_t k = 0; k < std::min(fx.v.size(), record.size()); ++k) {
                record[k] = static_cast<std::uint8_t>(fx.v[k]);
            }
            constexpr int kColonyPlanet = 2;
            if (record[3] != 0 && sabotaged >= 0 && ts.planets.count() > kPlanetSlotCount) {
                record[kSpyPlanetHigh] =
                    static_cast<std::uint8_t>(ts.espionage.colonies.u16(sabotaged, kColonyPlanet) >> 8);
            }
        }
        // Both kinds carry the empire and then the record's bytes.
        if ((fx.kind == EspEffectKind::message || fx.kind == EspEffectKind::message_leader) && fx.v.size() >= 2) {
            const std::size_t first = fx.kind == EspEffectKind::message ? 3 : 2;  // message: with the priority byte
            Message m;
            m.kind = static_cast<int>(fx.v[1]);
            for (std::size_t i = first; i < fx.v.size() && i - first < m.f.size(); ++i) {
                m.f[i - first] = static_cast<int>(fx.v[i]) & 0xFF;
            }
            c.message(static_cast<int>(fx.v[0]), m);
        }
    }
    ts.espionage.effects.clear();
}

// ---- leaders ----
// The recalculations and technology gains a leader's hire, arrival or new level brings (defined after the shells).
void leader_effect(Ctx& c, const LeaderEffect& e);
[[nodiscard]] bool leader_tech_gate(Ctx& c, int player, int tech);

template <class Fn>
void with_leaders(Ctx& c, Fn fn) {
    TurnState& ts = c.ts;
    LeaderState& st = ts.leader_state;
    Lend lend;
    lend.table(st.players, ts.players);
    lend.table(st.leaders, ts.leaders);
    lend.table(st.ships, ts.ships);
    lend.table(st.stars, ts.stars);
    Stream stream(ts, st.rng);
    // A call into another subsystem gets the loop's tables and generator back for its scope.
    const auto hand_back = [&ts, &st](const auto& call) {
        const auto swap = [&ts, &st] {
            std::swap(st.players, ts.players);
            std::swap(st.leaders, ts.leaders);
            std::swap(st.ships, ts.ships);
            std::swap(st.stars, ts.stars);
        };
        swap();
        ts.rng = st.rng;
        call();
        st.rng = ts.rng;
        swap();
    };
    st.on_effect = [&c, hand_back](const LeaderEffect& e) { hand_back([&c, &e] { leader_effect(c, e); }); };
    st.tech_gate = [&c, hand_back](int player, int tech) {
        bool may = false;
        hand_back([&] { may = leader_tech_gate(c, player, tech); });
        return may;
    };
    Leaders l(st, c.r.leaders);
    fn(l);
    st.on_effect = nullptr;
    st.tech_gate = nullptr;
    for (const auto& e : st.effects) {
        c.effect("leaders", {static_cast<std::int64_t>(e.kind), e.a, e.b});
    }
    st.effects.clear();
}

// ---- economy ----
// All seven tables: also the AI, the battles and the colony losses work on the economy shell.
void lend_economy(Lend& lend, TurnState& ts) {
    EconomyState& st = ts.economy_shell;
    lend.table(st.colonies, ts.colonies);
    lend.table(st.planets, ts.planets);
    lend.table(st.stars, ts.stars);
    lend.table(st.leaders, ts.leaders);
    lend.table(st.players, ts.players);
    lend.table(st.events, ts.events);
    lend.table(st.ships, ts.ships);
}

// Moves the shell's effects, messages and notes into the turn.
void economy_effects(Ctx& c) {
    TurnState& ts = c.ts;
    EconomyState& st = ts.economy_shell;
    for (const auto& x : st.effects) {
        c.effect("economy", {static_cast<std::int64_t>(x.kind), x.colony, x.value});
    }
    st.effects.clear();
    for (const auto& [empire, m] : st.messages) {
        c.message(empire, m);
    }
    st.messages.clear();
    for (auto& n : st.notes) {
        ts.notes.push_back(std::move(n));
    }
    st.notes.clear();
}

// The experience at which each crew level starts.
std::array<int, 5> crew_experience(const RuleMatrix<5, 4>& crew) {
    std::array<int, 5> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<int>(crew[i][0]);
    }
    return out;
}

// What the economy step of a turn needs besides the tables.
void set_up_economy(const Ctx& c, EconomyState& st, Economy& e) {
    const TurnState& ts = c.ts;
    e.set_ship_completion(crew_experience(c.r.crew), ts.options.tactical_combat_off != 0);
    e.set_ship_name_formats(ts.ship_name_format, ts.ship_name_format_short);
    e.set_design_cost([&c, &st](int player, const std::array<std::uint8_t, 99>& design) {
        DesignState ds;
        ds.players = st.players;
        ds.num_players = st.num_players;
        ds.current = c.r.small.fix_refit_value ? player : c.ts.current_player;  // whose technologies (#999)
        ShipDesign sd(c.r.design, ds);
        RecordTable d(kDesignRecord, 1);
        for (int k = 0; k < kDesignRecord; ++k) {
            d.w8(0, k, design[static_cast<std::size_t>(k)]);
        }
        return static_cast<int>(sd.cost_of_design(player, d));
    });
    e.use_spy_routine(true);
    e.use_building_routines(true);
    const auto planner = [&c, &st](const auto& fn) {
        Ai ai(st, c.r.economy, c.r.ai);
        ai.set_num_planets(c.ts.num_planets);
        ai.set_num_stars(c.ts.num_stars);
        ai.data() = c.ts.ai_data;
        return fn(ai);
    };
    e.set_queue_routines({
        .autobuild =
            [planner](int colony) {
                planner([colony](Ai& ai) {
                    ai.colony_calculation(colony);
                    ai.assign_colony_building(colony);
                });
            },
        .can_build = [planner](int colony,
                               int item) { return planner([=](Ai& ai) { return ai.can_build(colony, item); }); },
        .step_and_shipping = [planner](int colony) { planner([=](Ai& ai) { ai.colony_step_and_shipping(colony); }); },
    });
}

template <class Fn>
void with_economy(Ctx& c, Fn fn) {
    TurnState& ts = c.ts;
    EconomyState& st = ts.economy_shell;
    Lend lend;
    lend_economy(lend, ts);
    Stream stream(ts, st.rng);
    Economy e(st, c.r.economy);
    set_up_economy(c, st, e);
    fn(e);
    economy_effects(c);
}

// ---- AI colony planner (#140): the data pass, needs and planners on the economy tables ----
template <class Fn>
void with_ai(Ctx& c, Fn fn) {
    TurnState& ts = c.ts;
    EconomyState& st = ts.economy_shell;
    Lend lend;
    lend_economy(lend, ts);
    Stream stream(ts, st.rng);
    Ai ai(st, c.r.economy, c.r.ai);
    AiDesignEnv design_env;
    design_env.design = &c.r.design;
    design_env.crew = &c.r.crew;
    design_env.hull_names = ts.hull_names;
    design_env.colony_ship_name = ts.colony_ship_name;
    design_env.transport_name = ts.transport_name;
    design_env.outpost_ship_name = ts.outpost_ship_name;
    design_env.ship_name_format = ts.ship_name_format;
    design_env.ship_name_format_short = ts.ship_name_format_short;
    design_env.ship_names = &ts.ship_names;
    design_env.refit_list = &ts.ai_fleet_data.refit_list;
    design_env.tactical_off = ts.options.tactical_combat_off;
    design_env.no_design_global = ts.no_design_global;
    design_env.current_player = ts.current_player;
    design_env.stardate = static_cast<int>(ts.stardate);
    ai.set_design_env(&design_env);
    ai.set_num_planets(ts.num_planets);
    ai.set_num_stars(ts.num_stars);
    ai.data() = ts.ai_data;
    ai.needs() = ts.ai_needs;
    ai.strengths() = ts.ai_strengths;
    fn(ai);
    ts.ai_data = ai.data();
    ts.ai_needs = ai.needs();
    ts.ai_strengths = ai.strengths();
    ts.num_colonies = st.num_colonies;
    ts.num_ships = st.num_ships;
    economy_effects(c);
}

// ---- AI fleet pass (#192): the data pass tables (step 5) and the fleet planner (step 14) ----
// The scalars and rules the fleet planner reads.
AiFleetEnv fleet_env(Ctx& c) {
    const TurnState& ts = c.ts;
    AiFleetEnv e;
    e.difficulty = ts.difficulty;
    e.num_planets = ts.num_planets;
    e.num_stars = ts.num_stars;
    e.recalculate = !c.hooks.battles_alone;
    e.colonies_list_seen = ts.colonies_list_seen;
    e.event9_running = ts.diplomacy.flux_state == 2 || ts.diplomacy.flux_state == 4 || ts.diplomacy.flux_state == 6;
    e.design = &c.r.design;
    e.combat = &c.r.combat;
    e.research = &c.r.research;
    e.stardate = static_cast<int>(ts.stardate);
    e.monster_names = ts.monster_names;
    e.galaxy_width = ts.galaxy_width;
    e.galaxy_height = ts.galaxy_height;
    e.map_scale = ts.map_scale;
    return e;
}

std::optional<NearColony> near_colony(Ctx& c, int a, int b) {
    constexpr int kPlanetColony = 0, kColonyPop = 0xA;
    TurnState& ts = c.ts;
    std::swap(ts.diplomacy.core.players, ts.players);  // the diplomacy port holds the table
    AiFleets::NearTarget near;
    with_ai(c, [&](Ai& ai) {
        const AiFleetEnv env = fleet_env(c);
        ts.movement_shell.restrict_mode = ts.diplomacy.flux_state;
        AiFleets fl(ai, ts.movement_shell, c.r.movement, c.r.leaders, ts.ai_fleet_data, env);
        near = fl.near_target(a, b);
    });
    std::swap(ts.diplomacy.core.players, ts.players);
    const int colony = near.star == -1 ? -1 : static_cast<int>(ts.planets.i16(near.target.planet, kPlanetColony));
    OPENMOO2_LOG_TRACE("sim", "turn {}: empire {} looks for a colony of empire {} to threaten: colony {} at star {}",
                       turn_text(ts.stardate), a, b, colony, near.star);
    if (colony == -1) {
        return std::nullopt;
    }
    return NearColony{near.target.planet, near.star, near.target.ratio, ts.colonies.u8(colony, kColonyPop)};
}

// Step 14 inside with_ai: the economy shell holds the tables. A war the planner declares runs at once on the same
// player table (the next empire's planner reads the new treaties), with the generator of the step.
void fleet_pass(Ctx& c, Ai& ai) {
    TurnState& ts = c.ts;
    EconomyState& st = ai.state();
    AiFleetEnv env = fleet_env(c);
    env.declare_war = [&c, &ts, &st](int a, int b) {
        OPENMOO2_LOG_DEBUG("sim", "turn {}: the fleet planner of empire {} declares war on empire {}",
                           turn_text(ts.stardate), a, b);
        std::swap(ts.diplomacy.core.players, st.players);
        std::swap(ts.diplomacy.core.rng, st.rng);
        {
            Diplomacy d(ts.diplomacy, c.r.diplomacy, c.r.research);
            d.declare_war(a, b);
        }
        std::swap(ts.diplomacy.core.rng, st.rng);
        std::swap(ts.diplomacy.core.players, st.players);
        for (const auto& e : ts.diplomacy.effects) {
            c.effect("diplomacy", {static_cast<std::int64_t>(e.kind), e.a, e.b});
        }
        ts.diplomacy.effects.clear();
    };
    ts.movement_shell.restrict_mode = ts.diplomacy.flux_state;
    AiFleets fl(ai, ts.movement_shell, c.r.movement, c.r.leaders, ts.ai_fleet_data, env);
    fl.fleet_pass();
    for (const auto& e : fl.effects) {
        c.effect("ai_fleets", {static_cast<std::int64_t>(e.kind), e.a, e.b});
        if (e.kind == AiFleetEffectKind::monster_born || e.kind == AiFleetEffectKind::monster_left) {
            c.message_all(make_message(static_cast<MessageKind>(e.kind)).b(2, e.a));
        }
    }
}

// ---- movement (#139): the shell has one extra star record (the free map point) ----
template <class Fn>
bool with_movement(Ctx& c, Fn fn) {
    TurnState& ts = c.ts;
    MovementState& m = ts.movement_shell;
    m.num_ships = ts.num_ships;
    m.num_stars = ts.num_stars;
    m.num_players = ts.num_players;
    m.num_colonies = ts.num_colonies;
    m.game_mode = ts.game_mode;
    m.restrict_mode = ts.diplomacy.flux_state;
    m.moved = ts.interesting;
    bool ok = true;
    {
        Lend lend;
        lend.table(m.players, ts.players);
        lend.table(m.ships, ts.ships);
        lend.table(m.leaders, ts.leaders);
        lend.table(m.colonies, ts.colonies);
        lend.table(m.planets, ts.planets);
        m.take_stars(ts.stars);
        Stream stream(ts, m.rng);
        Movement mv(m, c.r.movement, c.r.leaders);
        ok = fn(mv);
        m.give_back_stars(ts.stars);
    }
    for (const auto& e : m.effects) {
        std::vector<std::int64_t> row{static_cast<std::int64_t>(e.kind)};
        row.insert(row.end(), e.v.begin(), e.v.end());
        c.effect("movement", std::move(row));
        movement_message(c, e);
    }
    m.effects.clear();
    ts.interesting = m.moved;
    return ok;
}

// ---- research ----
template <class Fn>
void with_research(Ctx& c, Fn fn) {
    TurnState& ts = c.ts;
    ResearchState& st = ts.research_shell;
    bool marks = false;
    {
        Lend lend;
        lend.table(st.players, ts.players);
        Stream stream(ts, st.rng);
        Research r(st, c.r.research);
        fn(r);
        for (const auto& e : st.effects) {
            c.effect("research", {static_cast<std::int64_t>(e.kind), e.player, e.value});
            marks = marks || e.kind == ResearchEffectKind::all_colonies_update;
        }
        st.effects.clear();
    }
    // A technology that shows on the stars: the original refreshes the marks of every star inside the gain.
    for (int s = marks ? ts.num_stars - 1 : -1; s >= 0; --s) {
        recalc_star_marks(ts.stars, ts.planets, ts.colonies, ts.players, s);
    }
}

// ---- events ----
// The random events; their calls into other areas are set up by event_step().
template <class Fn>
void with_events(Ctx& c, Fn fn) {
    TurnState& ts = c.ts;
    EventWorld& w = ts.event_world;
    Lend lend;
    lend.table(w.events, ts.events);
    lend.table(w.players, ts.players);
    lend.table(w.colonies, ts.colonies);
    lend.table(w.planets, ts.planets);
    lend.table(w.stars, ts.stars);
    lend.table(w.ships, ts.ships);
    lend.table(w.leaders, ts.leaders);
    Stream stream(ts, w.rng);
    Events e(w, c.r.events);
    fn(e);
    for (const auto& x : w.effects) {
        std::vector<std::int64_t> row{static_cast<std::int64_t>(x.kind)};
        row.insert(row.end(), x.v.begin(), x.v.end());
        c.effect("events", std::move(row));
    }
    w.effects.clear();
}

// ---- council ----
void star_marks(TurnState& ts, int star);
// The colony routines of the end-of-game bodies (defined with the battle step's helpers): a colony passes to `owner`
// (`destroy` false: the recalculations of 0xE481F) or is destroyed without a message (0xDCDAC).
void council_colony_routines(Ctx& c, int colony, int owner, bool destroy);

// 0xE481F, the part that changes records: the colony passes to `owner` (the pending order and transfer bytes are
// cleared, the colonists that belong to the old owner change their owner bits, the star's present mask gains the new
// owner). The recalculations the original runs at the end (colony figures, star marks of other systems) come with the
// next turn's colony passes.
void colony_to_empire(TurnState& ts, int colony, int owner) {
    constexpr int kColOwner = 0, kColPlanet = 2, kColCount = 0x0A, kColPops = 0x0C, kColTransfer = 0x13F,
                  kColOrder = 0x129, kPlanetStarAt = 2;
    const EmpireLayout& lay = layout_of(ts.players);
    const int old = ts.colonies.i8(colony, kColOwner);
    OPENMOO2_LOG_DEBUG("sim", "turn {}: colony {} passes from empire {} to empire {}", turn_text(ts.stardate), colony,
                       old, owner);
    if (ts.colonies.u8(colony, kColTransfer) != 0) {
        ts.colonies.w8(colony, kColTransfer, 0);
    }
    ts.colonies.w8(colony, kColOrder, 0);
    ts.colonies.w8(colony, kColOwner, owner & 0xFF);
    for (int k = ts.colonies.u8(colony, kColCount) - 1; k >= 0; --k) {
        const int at = kColPops + 4 * k;
        const auto w = static_cast<std::uint32_t>(ts.colonies.u16(colony, at));
        if (lay.home_of(w) == old) {
            ts.colonies.w16(colony, at, (w & ~lay.home) | lay.home_bits(owner));
        }
    }
    const int planet = ts.colonies.i16(colony, kColPlanet);
    star_marks(ts, ts.planets.u8(planet, kPlanetStarAt));
}

// The end of 0xE481F, after the recalculations: the colony's flag byte is cleared and the star's present mask gains
// the new owner.
void colony_to_empire_tail(RecordTable& colonies, const RecordTable& planets, RecordTable& stars, int colony,
                           int owner) {
    constexpr int kColPlanet = 2, kColFlag = 0xDC, kPlanetStarAt = 2, kStarPresent = 0x33;
    colonies.w8(colony, kColFlag, 0);
    const int star = planets.u8(colonies.i16(colony, kColPlanet), kPlanetStarAt);
    stars.add_to_mask(star, kStarPresent, 1 << (owner & 31));
}

// One call of the end-of-game bodies into another subsystem.
void apply_end_effect(Ctx& c, const EndEffect& e) {
    TurnState& ts = c.ts;
    switch (e.kind) {
        case EndEffectKind::colony_transfer:
            colony_to_empire(ts, e.v[0], e.v[1]);
            council_colony_routines(c, e.v[0], e.v[1], false);
            break;
        case EndEffectKind::star_refresh:
            star_marks(ts, e.v[0]);
            break;
        case EndEffectKind::ship_remove:
            OPENMOO2_LOG_TRACE("sim", "turn {}: ship {} goes with its empire", turn_text(ts.stardate), e.v[0]);
            with_movement(c, [&e](Movement& m) {
                m.remove_ship(e.v[0]);
                return true;
            });
            break;
        case EndEffectKind::leader_release:  // 0x933F2: out of the game, the experience of the next level
            OPENMOO2_LOG_TRACE("sim", "turn {}: leader {} leaves the game", turn_text(ts.stardate), e.v[0]);
            with_leaders(c, [&e](Leaders& l) { l.release(e.v[0]); });
            break;
        case EndEffectKind::leader_to_pool:  // 0x944A3
            OPENMOO2_LOG_TRACE("sim", "turn {}: officer {} goes back to the pool", turn_text(ts.stardate), e.v[0]);
            with_ai(c, [&c, &e](Ai& ai) {
                const AiFleetEnv env = fleet_env(c);
                AiFleets fl(ai, c.ts.movement_shell, c.r.movement, c.r.leaders, c.ts.ai_fleet_data, env);
                fl.officer_to_pool(e.v[0]);
            });
            break;
        case EndEffectKind::gain_tech:
            if (leader_tech_gate(c, e.v[0], e.v[1])) {
                gain_technology(c, e.v[0], e.v[1]);
            }
            break;
        case EndEffectKind::colony_destroy:
            council_colony_routines(c, e.v[0], -1, true);
            break;
        case EndEffectKind::fleet_update_a:
        case EndEffectKind::fleet_update_b:
            break;
    }
}

// The star hand-over, the absorption and the elimination of an empire (docs/re/council.md sections 5 and 9b,
// `Endgame`) on the loop's tables; what they leave to other routines (colonies, ships, officers, technologies) runs
// where the original calls it.
template <class Fn>
void with_endgame(Ctx& c, Fn fn) {
    TurnState& ts = c.ts;
    EndgameState es;
    es.num_players = ts.num_players;
    es.num_colonies = ts.num_colonies;
    es.num_ships = ts.num_ships;
    es.num_stars = ts.num_stars;
    // Whose eyes the owner marks have: the current player, whom a question of the battle step moves (0xE7CDB, #974).
    es.current = ts.current_player >= 0 && ts.current_player < ts.num_players ? ts.current_player : ts.council.current;
    es.galaxy_size = ts.galaxy_size;
    es.stardate = ts.stardate;
    const auto swap = [&ts, &es] {
        std::swap(es.players, ts.players);
        std::swap(es.colonies, ts.colonies);
        std::swap(es.planets, ts.planets);
        std::swap(es.stars, ts.stars);
        std::swap(es.leaders, ts.leaders);
        std::swap(es.ships, ts.ships);
    };
    es.apply = [&c, &swap](const EndEffect& e) {
        swap();
        apply_end_effect(c, e);
        swap();
    };
    swap();
    Endgame body(es, c.r.endgame);
    fn(body);
    swap();
}

// 0x8A4C4: the owner marks of all stars (+0x14: the empire the map shows there), as the original refreshes them when
// ships move, colonies are founded and battles are over.
void refresh_owner_marks(Ctx& c) {
    with_endgame(c, [](Endgame& body) { body.ship_icons_update(); });
}

// The hand-overs and absorptions the council code lists.
void apply_end_bodies(Ctx& c, const std::vector<CouncilEffect>& fx) {
    // Only an empire of the game gets them; a damaged save names others (#1561). What was only offered never gets here.
    const auto to_empire = [&c](const CouncilEffect& x) {
        if (x.v.back() >= 0 && x.v.back() < c.ts.num_players) {
            return true;
        }
        OPENMOO2_LOG_WARN("sim", "turn {}: [{}] would go to {}, there are {} empires; nothing is handed over",
                          turn_text(c.ts.stardate), joined(x.v), x.v.back(), c.ts.num_players);
        return false;
    };
    for (const CouncilEffect& x : fx) {
        if (x.kind == CouncilEffectKind::star_handover && x.v.size() == 3 && to_empire(x)) {
            OPENMOO2_LOG_DEBUG("sim", "turn {}: star hand-over [{}]", turn_text(c.ts.stardate), joined(x.v));
            with_endgame(c, [&x](Endgame& body) { body.star_handover(x.v[0], x.v[1], x.v[2]); });
        } else if (x.kind == CouncilEffectKind::absorb && x.v.size() == 2 && x.v[0] != x.v[1] && to_empire(x)) {
            OPENMOO2_LOG_DEBUG("sim", "turn {}: absorption of an empire [{}]", turn_text(c.ts.stardate), joined(x.v));
            with_endgame(c, [&x](Endgame& body) { body.absorb_empire(x.v[0], x.v[1]); });
        }
    }
}

// Lists what the council port reported, then runs its hand-overs and absorptions.
void council_effects(Ctx& c) {
    const std::vector<CouncilEffect> fx = std::move(c.ts.council.effects);
    c.ts.council.effects.clear();
    for (const auto& x : fx) {
        std::vector<std::int64_t> row{static_cast<std::int64_t>(x.kind)};
        row.insert(row.end(), x.v.begin(), x.v.end());
        c.effect("council", std::move(row));
    }
    apply_end_bodies(c, fx);
}

// Step 23: the stars marked for a hand-over and the empires that joined another one change hands.
void absorb_pass(Ctx& c) {
    TurnState& ts = c.ts;
    CouncilState& st = ts.council;
    const int slots = layout_of(ts.players).slots;
    // The hand-over marks of the stars live in the star records (+0x67 + empire).
    st.star_marks.assign(static_cast<std::size_t>(std::max(ts.num_stars, 0)), {});
    for (int s = 0; s < ts.num_stars; ++s) {
        for (int p = 0; p < slots; ++p) {
            st.star_marks[static_cast<std::size_t>(s)][static_cast<std::size_t>(p)] =
                static_cast<std::uint8_t>(ts.stars.u8_of(s, kStarHandover, p));
        }
    }
    {
        Lend lend;
        lend.table(st.players, ts.players);
        Stream stream(ts, st.rng);
        Council(st, c.r.council).absorb_vassals();
    }
    for (int s = 0; s < ts.num_stars; ++s) {
        for (int p = 0; p < slots; ++p) {
            ts.stars.w8_of(s, kStarHandover, p,
                           st.star_marks[static_cast<std::size_t>(s)][static_cast<std::size_t>(p)]);
        }
    }
    council_effects(c);
}

// One effect of the running session on the loop's tables.
void council_session_effect(Ctx& c, const CouncilEffect& x) {
    std::vector<std::int64_t> row{static_cast<std::int64_t>(x.kind)};
    row.insert(row.end(), x.v.begin(), x.v.end());
    c.effect("council", std::move(row));
    const auto& v = x.v;
    // The original names the elected empire first, but it is the person who refuses the ruling and so ends it all.
    constexpr auto kBy = Diplomacy::EndedBy::second;
    // The refusal of one's own election ends trade, research and tribute with the war. Where a campaign holds the war
    // back, they wait with it: declare_war() ends them all (#2326).
    const auto waits = [&c, &v] {
        return c.ts.council.session == council_human_elected && v.size() >= 2 &&
               treaty_locked(c.ts.players, v[0], v[1], c.ts.stardate);
    };
    switch (x.kind) {
        case CouncilEffectKind::relation_event:
            with_diplomacy(c, [&v](Diplomacy& d) { d.relation_event(v[0], v[1], v[2], v[3]); });
            break;
        case CouncilEffectKind::end_trade:
            if (!waits()) {
                with_diplomacy(c, [&v](Diplomacy& d) { d.end_trade(v[0], v[1], kBy); });
            }
            break;
        case CouncilEffectKind::end_research:
            if (!waits()) {
                with_diplomacy(c, [&v](Diplomacy& d) { d.end_research(v[0], v[1], kBy); });
            }
            break;
        case CouncilEffectKind::end_tribute:
            if (!waits()) {
                with_diplomacy(c, [&v](Diplomacy& d) { d.end_tribute(v[0], v[1], kBy); });
            }
            break;
        case CouncilEffectKind::break_treaty:
            with_diplomacy(c, [&v](Diplomacy& d) { d.break_treaty(v[0], v[1], kBy); });
            break;
        case CouncilEffectKind::declare_war:
            // Only a refusal sends this effect. A meeting without an answer leaves no debt (#2326).
            if (waits()) {
                owe_council_war(c.ts.players, v[0], v[1]);
                break;
            }
            with_diplomacy(c, [&v](Diplomacy& d) { d.declare_war(v[0], v[1], kBy); });
            break;
        case CouncilEffectKind::star_handover:
            c.ts.stars.w8_of(v[0], kStarHandover, v[1], 0xFF);
            apply_end_bodies(c, {x});
            break;
        case CouncilEffectKind::absorb:
            apply_end_bodies(c, {x});
            break;
        default:
            break;  // clips and scores: the screens read the list
    }
}

// The meeting itself: the AIs vote, then the human is asked, then the count and what follows. Every vote changes
// relations at once, and a refused ruling ends agreements, hands empires over and starts the war.
void council_session(Ctx& c) {
    TurnState& ts = c.ts;
    CouncilState& st = ts.council;
    constexpr int kStarOrbits = 0x4A, kPlanetKind = 4;
    const int slots = layout_of(ts.players).slots;
    // The hand-over marks of the stars the answer may move. A star given up in a battle of this turn has only an offer
    // (`handed_over`, no number of an empire): it waits for step 5 of the next turn, which knows how to read it.
    st.star_marks.assign(static_cast<std::size_t>(std::max(ts.num_stars, 0)), {});
    for (int s = 0; s < ts.num_stars; ++s) {
        for (int p = 0; p < slots; ++p) {
            const int mark = ts.stars.i8_of(s, kStarHandover, p);
            st.star_marks[static_cast<std::size_t>(s)][static_cast<std::size_t>(p)] =
                static_cast<std::uint8_t>(layout_of(ts.players).is_handed_over(mark) ? -1 : mark);
        }
    }
    std::array<std::array<int, 2>, 5> orbits{};  // kind and colony owner of the planets at star 0
    for (int k = 0; k < 5; ++k) {
        const int planet = ts.stars.i16(0, kStarOrbits + 2 * k);
        const int colony = planet >= 0 ? ts.planets.i16(planet, 0) : -1;
        orbits[static_cast<std::size_t>(k)] = {planet >= 0 ? ts.planets.u8(planet, kPlanetKind) : -1,
                                               colony >= 0 ? ts.colonies.u8(colony, 0) : -1};
    }
    st.orion_owner = Council::orion_owner_of(orbits);
    {
        Lend lend;
        lend.table(st.players, ts.players);
        Stream stream(ts, st.rng);
        Council council(st, c.r.council, [&](const CouncilEffect& x) {
            if (x.kind == CouncilEffectKind::council_win_clips) {
                static_cast<void>(council_ceremony(st.rng, st.voters.size()));  // before the clips; its draws count
            }
            // The other ports need the player table and the generator of the loop back for it.
            std::swap(st.players, ts.players);
            ts.rng = st.rng;
            ts.diplomacy.mode = st.session;  // one value in the original
            council_session_effect(c, x);
            st.rng = ts.rng;
            std::swap(st.players, ts.players);
        });
        council.open();
        CouncilState meeting = st;     // with the lent player table
        meeting.rng.set_log(nullptr);  // council_outcome draws from it: not a draw of this turn
        const CouncilPlan plan = c.hooks.council_vote(meeting, c.r.council);
        OPENMOO2_LOG_DEBUG(
            "sim", "turn {}: council candidates {} and {}, tally {}:{} of {}, the human votes {} answers {}",
            turn_text(ts.stardate), st.cand[0], st.cand[1], st.tally[0], st.tally[1], st.total, plan.vote, plan.answer);
        council.finish(plan.vote, plan.answer);
    }
    ts.diplomacy.mode = st.session;
    // A refused ruling is the last war: what somebody asked before the meeting would end it or trade in it (#1715).
    const bool elected = st.session == council_human_elected || st.session == council_other_elected;
    if (elected && st.winner == -1 && c.r.diplomacy.fix_outdated_requests) {
        drop_requests(ts);
    }
}

// Step 46: does a council convene this turn? Then the session runs, when somebody answers for the human.
void council_trigger(Ctx& c) {
    TurnState& ts = c.ts;
    CouncilState& st = ts.council;
    st.marked_stars = 0;
    for (int s = 0; s < ts.num_stars; ++s) {
        st.marked_stars += ts.stars.u8(s, kStarMarkOwner) != 0xFF ? 1 : 0;
    }
    bool convened = false;
    {
        Lend lend;
        lend.table(st.players, ts.players);
        Stream stream(ts, st.rng);
        convened = Council(st, c.r.council).trigger();
    }
    OPENMOO2_LOG_DEBUG("sim", "turn {}: council convened={} marked stars={} of {} session by {}",
                       turn_text(ts.stardate), convened, st.marked_stars, ts.num_stars,
                       c.hooks.council_vote ? "the hook" : "nobody");
    if (convened) {
        c.effect("council", {-1});  // a council convenes this turn
        if (c.hooks.council_vote) {
            council_session(c);
            // A refused ruling hands colonies over, and the news of this turn come later (#2587).
            with_events(c, [](Events& e) { e.follow_owners(); });
        } else {
            ts.notes.emplace_back("a council convened; nobody votes for the human, the session was skipped");
        }
    }
    council_effects(c);
}

// ---- steps with a small body of their own ----
// Step 16: every living computer empire chooses what to research.
void ai_research_pass(Ctx& c) {
    // The pass starts with the empire rating table again (the original's 100 rnd(2) draws; its data pass of step 5
    // builds it too): without these draws every later step of the turn runs on a shifted generator.
    if (c.hooks.ai_ratings) {
        c.hooks.ai_ratings(c.ts);
    } else {
        with_ai(c, [&c](Ai& ai) {
            const AiFleetEnv env = fleet_env(c);
            AiFleets fl(ai, c.ts.movement_shell, c.r.movement, c.r.leaders, c.ts.ai_fleet_data, env);
            fl.empire_ratings();
        });
    }
    // The empires, highest first: the AIs that are still alive (the human is empire 0 and never takes part).
    std::vector<int> order;
    for (int p = c.ts.num_players - 1; p >= 0; --p) {
        if (!eliminated(c.ts, p) && is_ai(c.ts, p)) {
            order.push_back(p);
        }
    }
    with_research(c, [&c, &order](Research& r) {
        for (const int p : order) {
            const auto target = r.ai_select_target(p);
            if (!target.has_value()) {
                c.fail("research", "an AI target choice the original would not leave");
                return;
            }
            OPENMOO2_LOG_DEBUG("sim", "turn {}: computer empire {} researches field {}", turn_text(c.ts.stardate), p,
                               c.ts.research_shell.players.u8(p, 0x321));
            ai_changes_picks(c.ts.research_shell.players, p);
        }
    });
}

// The ship design routines on the loop's tables and generator, for the designs of empire `p`.
template <class Fn>
void with_ship_design(Ctx& c, int p, Fn fn) {
    TurnState& ts = c.ts;
    DesignState ds;
    Lend lend;
    lend.table(ds.players, ts.players);
    lend.table(ds.ships, ts.ships);
    ds.num_ships = ts.num_ships;
    ds.num_players = ts.num_players;
    // Whose prices the weapons have: the human who sat at the computer last, or the empire itself.
    ds.current = c.r.design.fix_own_prices ? p : ts.current_player;
    ds.tactical_off = ts.options.tactical_combat_off;
    ds.stardate = static_cast<int>(ts.stardate);
    ds.rng = ts.rng;
    ds.ship_names = &ts.ship_names;
    ds.scout_name = ts.scout_name;
    ShipDesign sd(c.r.design, ds);
    fn(sd);
    ts.rng = ds.rng;
}

// The ship design update of an empire (0x57112, `update_player_ship_designs`): strategic designs with Tactical Combat
// off; with it on a human's slots are refreshed and an AI designs its five warship classes (draws).
void design_update(Ctx& c, int p) {
    OPENMOO2_LOG_TRACE("sim", "turn {}: ship designs of empire {} updated (computer={})", turn_text(c.ts.stardate), p,
                       is_ai(c.ts, p));
    with_ship_design(c, p, [&c, p, ai = is_ai(c.ts, p)](ShipDesign& sd) {
        sd.update_player_ship_designs(p, c.ts.hull_names, ai, c.ts.difficulty, c.ts.no_design_global);
    });
}

// The designs of a new game (0x54FBF). The original writes them again, over whatever an empire has, when it completes
// the fields a pre-warp game starts with (0x16, 0x37 and 0x39).
void first_designs(Ctx& c, int p) {
    with_ship_design(c, p, [&c, p](ShipDesign& sd) {
        sd.init_player_ship_designs(p, c.ts.hull_names, c.ts.options.civilization_level == 2, c.ts.difficulty);
    });
}

// fix.design.research_prices: the stored designs of a person cost what they cost now. No draw; ships already ordered
// keep their price; computer empires stay as they are, so the difficulty does not move (#2069).
void reprice_person(Ctx& c, int p) {
    if (!is_ai(c.ts, p)) {
        with_ship_design(c, p, [p](ShipDesign& sd) { sd.reprice_designs(p); });
    }
}

// Research with the design update inside the gains: every gained app that recomputes the design lists runs the
// empire's design update at that point of the gain (with Tactical Combat on an AI designs its five warship classes),
// before the rest of the gain draws (a Random_research reveal). The original does it in this order (verified: turn
// oL-t11 -> t12 of #192, the reveal's rnd(1) follows the design rolls). The supply range, best drive and speed of all
// empires (0x10038C) follow right after the designs.
template <class Fn>
void with_research_designs(Ctx& c, Fn fn) {
    ResearchState& st = c.ts.research_shell;
    // The loop's player table and generator are lent to the research shell: hand them back for each of these.
    const auto lent_back = [&c, &st](const auto& body) {
        std::swap(st.players, c.ts.players);
        c.ts.rng = st.rng;
        body();
        st.rng = c.ts.rng;
        std::swap(st.players, c.ts.players);
    };
    st.on_design_lists = [&c, &lent_back](int player) {
        lent_back([&c, player] {
            design_update(c, player);
            with_movement(c, [](Movement& m) {
                m.update_empires();
                return true;
            });
        });
    };
    st.on_recalculation = [&c, &lent_back](ResearchEffectKind kind, int player) {
        lent_back([&c, kind, player] {
            if (kind == ResearchEffectKind::extra_recalc) {
                first_designs(c, player);
                return;
            }
            if (kind == ResearchEffectKind::recalc_colonies) {
                with_ai(c, [player](Ai& ai) { ai.player_calculations(player); });
                return;
            }
            if (kind == ResearchEffectKind::reprice_designs) {
                reprice_person(c, player);
                return;
            }
            for (int s = c.ts.num_stars - 1; s >= 0; --s) {
                recalc_star_marks(c.ts.stars, c.ts.planets, c.ts.colonies, c.ts.players, s);
            }
        });
    };
    with_research(c, fn);
    st.on_design_lists = nullptr;
    st.on_recalculation = nullptr;
}

// A technology gain (0xE4204) with everything the original runs inside it (with_research_designs).
void gain_technology(Ctx& c, int player, int tech) {
    OPENMOO2_LOG_DEBUG("sim", "turn {} step {}: empire {} gains technology {}", turn_text(c.ts.stardate), c.step,
                       player, tech);
    with_research_designs(c, [&c, player, tech](Research& r) {
        if (!r.gain_app(player, tech)) {
            c.fail("research", "a technology gain the original would not leave");
        }
    });
}

// Whether `player` can get technology `tech` at all (a leader's gift, a hand-over).
bool leader_tech_gate(Ctx& c, int player, int tech) {
    bool may = false;
    with_research(c, [&may, player, tech](Research& r) { may = r.may_get(player, tech); });
    OPENMOO2_LOG_TRACE("sim", "turn {}: may empire {} get technology {}: {}", turn_text(c.ts.stardate), player, tech,
                       may);
    return may;
}

void leader_effect(Ctx& c, const LeaderEffect& e) {
    OPENMOO2_LOG_TRACE("sim", "turn {} step {}: leader effect {} ({}, {})", turn_text(c.ts.stardate), c.step,
                       static_cast<int>(e.kind), e.a, e.b);
    switch (e.kind) {
        case LeaderEffectKind::recalc_star:
            with_ai(c, [&e](Ai& ai) { ai.star_calculation(e.a, e.b); });
            break;
        case LeaderEffectKind::recalc_empire:
            with_ai(c, [&e](Ai& ai) { ai.player_calculations(e.a); });
            break;
        case LeaderEffectKind::gain_tech:
            gain_technology(c, e.a, e.b);
            break;
    }
}

// ---- the event steps (26 creation, 28 effects; docs/re/events.md "In the turn loop", #210) ----
// The event world holds the loop's tables and generator while an event step runs; a call into another subsystem gets
// them back for its scope.
class EventLendBack {
public:
    explicit EventLendBack(TurnState& ts) : ts_(ts) {
        swap();
        ts_.rng = ts_.event_world.rng;
    }
    EventLendBack(const EventLendBack&) = delete;
    EventLendBack& operator=(const EventLendBack&) = delete;
    ~EventLendBack() {
        ts_.event_world.rng = ts_.rng;
        swap();
    }

private:
    void swap() {
        EventWorld& w = ts_.event_world;
        std::swap(w.events, ts_.events);
        std::swap(w.players, ts_.players);
        std::swap(w.colonies, ts_.colonies);
        std::swap(w.planets, ts_.planets);
        std::swap(w.stars, ts_.stars);
        std::swap(w.ships, ts_.ships);
        std::swap(w.leaders, ts_.leaders);
    }
    TurnState& ts_;
};

// The technologies an event of kind 0 offers (0x58853): the strongest beam weapon of all empires (by top damage; the
// weapon of field 0x4A counts as weapon 10) and the best shield of all empires. The victim gets the beam weapon of a
// non-special field whose top damage is at most 50 above that weapon's (the closest, the strongest itself counting as
// a gap of 1), unless it knows it, and the shield unless it knows it. No draws.
std::vector<int> event_tech_choices(const RecordTable& players, int num_players, const DesignRules& d,
                                    const CombatRules& combat, int victim) {
    constexpr int kTechKnown = 0x117, kSpecialField = 0x4A, kMaxGap = 0x32, kNoGap = 200;
    const TechLookups tech(players, d, combat);
    const auto row = [&d](int w) -> const auto& { return d.weapon[static_cast<std::size_t>(w)]; };
    const auto top = [&row](int w) { return static_cast<int>(static_cast<std::int16_t>(row(w)[5])); };
    const auto app = [&row](int w) { return static_cast<int>(row(w)[0]); };
    const auto field = [&d](int a) {
        return a >= 0 && a < kResearchApps ? static_cast<int>(d.app_field[static_cast<std::size_t>(a)]) : -1;
    };
    const auto known = [&players, victim](int a) { return players.u8(victim, kTechKnown + a) == 3; };
    int best_shield = 0;
    int best_beam = 3;
    for (int p = 0; p < num_players; ++p) {
        best_shield = std::max(best_shield, tech.shield(p));
        const int b = tech.beam(p);
        if (top(b) > top(best_beam)) {
            best_beam = b;
        }
    }
    const int shield_app = static_cast<int>(d.shield[static_cast<std::size_t>(best_shield)][0]);
    if (field(app(best_beam)) == kSpecialField) {
        best_beam = 10;
    }
    int gap = kNoGap;
    int pick = -1;
    for (int i = 1; i < 0x28; ++i) {
        if (row(i)[1] != 0 || field(app(i)) == kSpecialField) {
            continue;
        }
        const int diff = static_cast<std::int16_t>(top(i) - top(best_beam));
        if (diff < 0 || diff > gap || diff > kMaxGap || known(app(i))) {
            continue;
        }
        pick = i;
        gap = i == best_beam ? 1 : diff;
    }
    std::vector<int> out;
    if (gap < kNoGap && pick >= 0) {
        out.push_back(app(pick));
    }
    if (!known(shield_app)) {
        out.push_back(shield_app);
    }
    std::erase_if(out, [&](int a) { return technology_locked(players, victim, a); });  // a campaign (#2502)
    OPENMOO2_LOG_TRACE("sim", "an event offers empire {} the technologies [{}]", victim, joined(out));
    return out;
}

// The fleet an event of kind 28 sends on at once (0x100519): one of the victim's ships in flight that is not one turn
// from its goal is picked (reservoir draw, ship slots from the highest), then every ship of the victim flying with it
// (same position, goal and speed) arrives at the goal. {found, ships arrived, goal star}.
std::array<int, 3> event_fleet_pick(Ctx& c, int victim) {
    TurnState& ts = c.ts;
    constexpr int kOwner = 0x63, kMode = 0x64, kTrip = 0x65, kX = 0x67, kY = 0x69, kSpeed = 0x6C, kLeft = 0x6D;
    EventLendBack back(ts);
    int pick = -1;
    int n = 0;
    for (int s = ts.num_ships - 1; s >= 0; --s) {
        if (ts.ships.i8(s, kOwner) == victim && ts.ships.u8(s, kMode) == 1 && ts.ships.u8(s, kLeft) != 1) {
            ++n;
            if (ts.rng.rnd(static_cast<std::uint32_t>(n)) == 1) {
                pick = s;
            }
        }
    }
    if (pick < 0) {
        OPENMOO2_LOG_DEBUG("sim", "turn {}: the fleet event finds no ship of empire {} in flight",
                           turn_text(ts.stardate), victim);
        return {0, 0, 0};
    }
    const int trip = ts.ships.i16(pick, kTrip);
    const int x = ts.ships.i16(pick, kX);
    const int y = ts.ships.i16(pick, kY);
    const int dest = trip - 500;
    int count = 0;
    with_movement(c, [&](Movement& m) {
        const RecordTable& sh = ts.movement_shell.ships;
        for (int s = ts.num_ships - 1; s >= 0; --s) {
            if (sh.i8(s, kOwner) == victim && sh.u8(s, kMode) == 1 && sh.i16(s, kX) == x && sh.i16(s, kY) == y &&
                sh.i16(s, kTrip) == trip && sh.u8(s, kSpeed) == sh.u8(pick, kSpeed)) {
                m.arrive(s, dest);
                ++count;
            }
        }
        return true;
    });
    OPENMOO2_LOG_DEBUG("sim", "turn {}: the fleet event brings {} ships of empire {} (one of {}) to star {}",
                       turn_text(ts.stardate), count, victim, n, dest);
    return {1, count, dest};
}

constexpr int kShipOwnerField = 0x63;
// The hull class of a warship, -1 for a colony ship, an outpost ship or a transport.
int warship_class(const RecordTable& ships, int slot) {
    constexpr int kHull = 0x10, kKind = 0x11;
    return ships.u8(slot, kKind) == 0 ? ships.u8(slot, kHull) : -1;
}

// Runs `fn(fleets, colony loss)` on the event step's tables (defined after the battle shells it shares).
void with_event_fleets(Ctx& c, const std::function<void(AiFleets&, ColonyLoss&)>& fn);

// Applies one effect of the event code where the original calls the other subsystem.
void apply_event_effect(Ctx& c, const EventEffect& e) {
    TurnState& ts = c.ts;
    OPENMOO2_LOG_DEBUG("sim", "turn {}: event effect {} [{}]", turn_text(ts.stardate), static_cast<int>(e.kind),
                       joined(e.v));
    const auto v = [&e](std::size_t i) { return i < e.v.size() ? static_cast<int>(e.v[i]) : 0; };
    switch (e.kind) {
        case EventEffectKind::gain_tech: {
            EventLendBack back(ts);
            gain_technology(c, v(0), v(1));
            break;
        }
        case EventEffectKind::research_complete: {
            EventLendBack back(ts);
            with_research_designs(c, [&c, &v](Research& r) {
                if (!r.complete_field(v(0), v(1), v(2))) {
                    c.fail("research", "a research completion the original would not leave");
                }
            });
            break;
        }
        case EventEffectKind::recalc: {
            // One colony recalculated (0xE2A70): colony step, the owner's food shipping and sums.
            EventLendBack back(ts);
            with_ai(c, [&v](Ai& ai) { ai.colony_calculation(v(0)); });
            break;
        }
        case EventEffectKind::planet_changed:
            queue_delete_item(ts.event_world.colonies, v(0), v(1));
            break;
        case EventEffectKind::relation: {
            EventLendBack back(ts);
            // The repaired event keeps to the limits of a relation by itself (#819), whatever fix.diplomacy.* says.
            const bool limits = c.r.events.fix_diplomatic_events;
            with_diplomacy(c, [&v, limits](Diplomacy& d) { d.relation_event(v(0), v(1), v(2), v(3), 0, 0, limits); });
            break;
        }
        case EventEffectKind::leader_lost: {
            EventLendBack back(ts);
            with_movement(c, [&v](Movement& m) {
                m.leader_dismiss(v(0));
                return true;
            });
            break;
        }
        case EventEffectKind::ship_lost: {
            EventLendBack back(ts);
            c.count(MapCountKind::ship_lost, ts.ships.i8(v(0), kShipOwnerField), -1, warship_class(ts.ships, v(0)));
            with_movement(c, [&v](Movement& m) {
                m.remove_ship(v(0));
                return true;
            });
            break;
        }
        case EventEffectKind::damage:
            break;  // the hook `damage` of event_step applies it: the event reads the losses
        case EventEffectKind::spawn_monster:
            with_event_fleets(c, [&v](AiFleets& fl, ColonyLoss&) { fl.monster_arrives(v(0), v(1)); });
            break;
        case EventEffectKind::colony_dies:
            if (v(1) == -1) {  // the star explodes: the colony goes without the message the others are counted by
                EventLendBack back(ts);
                constexpr int kColonyOwner = 0, kColonyPlanet = 2, kColonyOutpost = 6;
                if (ts.colonies.u8(v(0), kColonyOutpost) == 0) {
                    c.count(MapCountKind::colony_lost, ts.colonies.i8(v(0), kColonyOwner), -1, -1,
                            ts.colonies.i16(v(0), kColonyPlanet));
                }
            }
            {
                EventLendBack back(ts);
                constexpr int kColonyPlanet = 2;
                c.effect(kColonyGone, {v(0), ts.colonies.i16(v(0), kColonyPlanet)});
            }
            with_event_fleets(c, [&v](AiFleets&, ColonyLoss& loss) { loss.destroy_colony(v(0), v(1)); });
            break;
        case EventEffectKind::ship_lost_of: {
            int lost = -1;
            with_event_fleets(c, [&v, &c, &lost](AiFleets& fl, ColonyLoss&) {
                lost = fl.lose_ship_in_flight(v(0));
                const AiFleets::FlightLoss& l = fl.last_flight_loss();
                for (int emp = c.ts.num_players - 1; emp >= 0; --emp) {
                    c.message(emp, beast_message(l.ship == -1 ? 0xFFFF : l.ship, l.star, l.leader & 0xFF,
                                                 l.leader == -1 ? 0 : l.fate, emp == v(0)));
                }
            });
            {
                EventLendBack back(ts);
                refresh_owner_marks(c);  // the end of 0x100618: a colony founded this turn is marked here already
                if (lost >= 0) {
                    c.count(MapCountKind::ship_lost, v(0), -1, warship_class(ts.ships, lost));
                }
            }
            break;
        }
        case EventEffectKind::tech_choices:
        case EventEffectKind::max_pop:
        case EventEffectKind::fleet_pick:
            break;  // records of the hooks
    }
}

// Steps 26 (`create`: may a new event start?) and 28 (what the running events do): sets the calls into the other areas
// and runs the port.
void event_step(Ctx& c, bool create) {
    TurnState& ts = c.ts;
    EventHooks& h = ts.event_world.hooks;
    h.tech_choices = [&c](int victim) {
        return event_tech_choices(c.ts.event_world.players, c.ts.num_players, c.r.design, c.r.combat, victim);
    };
    h.fleet_pick = [&c](int victim) { return event_fleet_pick(c, victim); };
    h.max_pop = [&c](int col, int player) {
        EventLendBack back(c.ts);
        const int planet = c.ts.colonies.i16(col, 2);
        int mp = 0;
        with_economy(c, [&](Economy& e) { mp = e.max_population(planet, player); });
        return mp;
    };
    h.damage = [&c](const std::vector<std::uint8_t>& request) {
        BombRecord rec{};
        std::copy_n(request.begin(), std::min(request.size(), rec.size()), rec.begin());
        with_event_fleets(c, [&rec](AiFleets&, ColonyLoss& loss) { loss.apply_bomb_hits(rec); });
        return std::vector<std::uint8_t>(rec.begin(), rec.end());
    };
    h.apply = [&c](const EventEffect& e) { apply_event_effect(c, e); };
    h.kept_research = [&c](int empire, int field, std::int32_t points) {
        std::int32_t kept = 0;
        EventLendBack back(c.ts);
        with_research(c, [&](Research& r) { kept = r.surplus_after(empire, field, points); });
        return kept;
    };
    with_events(c, [create](Events& e) {
        if (create) {
            e.determine_event();
        } else {
            e.turn_effects();
        }
    });
    h = EventHooks{};
}

ColonyAttackRules colony_rules(const Ctx& c);
ColonyAttackEnv colony_env(Ctx& c, Ai& ai, AiFleets& fl, EconomyState& st, ColonyLoss*& loss);

// The deficit sale of one empire before its income is added (0xEE0B0, `Ai::cover_deficit`). The research-fallback flag
// sells buildings even without a deficit, so the Ai only starts when either holds. Leaders go back to the pool through
// the leader port on the same tables; a sold building takes everything with it that hangs on it (0x145EA).
void deficit_sale(Ctx& c, int p) {
    TurnState& ts = c.ts;
    const std::int64_t sum = static_cast<std::int64_t>(static_cast<std::int32_t>(ts.players.u32(p, kTreasury))) +
                             ts.players.i16(p, kNetIncome);
    const bool deficit = static_cast<std::int32_t>(static_cast<std::uint32_t>(sum & 0xFFFFFFFF)) < 0;
    if (!deficit && ts.players.u8(p, 0x59D) == 0) {
        return;
    }
    OPENMOO2_LOG_DEBUG("sim",
                       "turn {}: empire {} sells to cover its costs (treasury after income {}, research flag {})",
                       turn_text(ts.stardate), p, sum, ts.players.u8(p, 0x59D));
    with_ai(c, [&c, p](Ai& ai) {
        TurnState& t = c.ts;
        EconomyState& st = ai.state();
        Ai::DeficitHooks h;
        h.release_leader = [&c, &t, &st](int lid) {
            LeaderState& ls = t.leader_state;
            std::swap(ls.players, st.players);
            std::swap(ls.leaders, st.leaders);
            std::swap(ls.ships, st.ships);
            std::swap(ls.stars, st.stars);
            {
                Leaders l(ls, c.r.leaders);
                l.release(lid);
            }
            std::swap(ls.stars, st.stars);
            std::swap(ls.ships, st.ships);
            std::swap(ls.leaders, st.leaders);
            std::swap(ls.players, st.players);
        };
        h.app_kind = [&c](int app) {
            const auto& kinds = c.r.research.app_kind;
            return app >= 0 && static_cast<std::size_t>(app) < kinds.size() ? kinds[static_cast<std::size_t>(app)] : 0;
        };
        h.message = [&c](int player, const std::array<int, 4>& m) {
            c.effect("deficit", {player, m[0], m[1], m[2], m[3]});
            const auto kind = static_cast<MessageKind>(m[0]);
            // A sold building is a colony message: its planet number may be above a byte (#715).
            Message sent = kind == MessageKind::colony ? colony_message(ColonyNote::scrapped, m[1])
                                                       : make_message(kind).w(2, m[1]);
            c.message(player, sent.w(4, m[2]).w(6, m[3]));
        };
        h.spies_left = [&c](int player, int number) { c.effect(kSpiesLeft, {player, number}); };
        const AiFleetEnv env = fleet_env(c);
        t.movement_shell.restrict_mode = t.diplomacy.flux_state;
        AiFleets fl(ai, t.movement_shell, c.r.movement, c.r.leaders, t.ai_fleet_data, env);
        ColonyLoss* loss_ptr = nullptr;
        const ColonyAttackRules rules = colony_rules(c);
        const ColonyAttackEnv cae = colony_env(c, ai, fl, st, loss_ptr);
        ColonyLoss loss(st, rules, cae);
        loss_ptr = &loss;
        h.remove_building = [&loss](int colony, int id) { loss.remove_building(colony, id); };
        ai.cover_deficit(p, h);
    });
}

// The "new this turn" flag (+0x80) of every ship of a computer empire is cleared, so the next colony pass counts the
// ships completed in this turn as users of command points (+0x3C). A human's flags stay until the human's report of
// the new ships. Ship slots descending, owners 0..7 (verified: the original's step 31 ends with this loop; turn
// oL-t07 -> t08 of #192).
void clear_new_ai_ships(TurnState& ts) {
    constexpr int kShipNewFlag = 0x80, kShipOwnerByte = 0x63;
    for (int s = ts.num_ships - 1; s >= 0; --s) {
        const int owner = ts.ships.i8(s, kShipOwnerByte);
        if (layout_of(ts.players).empire(owner) && owner < ts.players.count() && is_ai(ts, owner)) {
            ts.ships.w8(s, kShipNewFlag, 0);
        }
    }
}

// The end of step 31 for one empire: the warning of an empty treasury and the mark that something needs a look.
void warn_of_shortages(Ctx& c, int p) {
    TurnState& ts = c.ts;
    if (ts.players.i16(p, kNetIncome) < 0 && static_cast<std::int32_t>(ts.players.u32(p, kTreasury)) < 50) {
        c.message(p, make_message(MessageKind::treasury)
                         .w(2, static_cast<int>(ts.players.u32(p, kTreasury) & 0xFFFF))
                         .w(4, ts.players.i16(p, kNetIncome)));
    }
    // Flag the empire when its net income or its freighter capacity is negative (save 0x31FC9 + p).
    if (p < static_cast<int>(ts.interesting.size()) && (ts.players.i16(p, 0xB0) < 0 || ts.players.i16(p, 0x38) < 0)) {
        ts.interesting[static_cast<std::size_t>(p)] = 1;
    }
}

// fix.turn.economy_step_first, at the place step 31 has in 1.31: what it counts and warns of goes by the colonies and
// technologies of the end of the turn (#2006, #2007). The money and the research were booked before.
void close_early_booking(Ctx& c) {
    TurnState& ts = c.ts;
    for (int p = ts.num_players - 1; p >= 0; --p) {
        if (eliminated(ts, p)) {
            continue;
        }
        with_research(c, [&c, p](Research& r) {
            c.ts.research_shell.players.w32(p, kKnownCost, static_cast<std::int64_t>(r.known_cost(p)));
        });
        warn_of_shortages(c, p);
    }
}

// Step 31, the empires from the last to the first: sale at a deficit, income, empire sums, the research check with its
// gains, the warning of an empty treasury.
void player_economy_step(Ctx& c) {
    TurnState& ts = c.ts;
    for (int p = ts.num_players - 1; p >= 0 && c.rep.ok; --p) {
        if (eliminated(ts, p)) {
            continue;
        }
        deficit_sale(c, p);
        // Income into the treasury (wraps like the original's 32-bit word), then the empire sums again (0xE2710).
        ts.players.w32(p, kTreasury,
                       static_cast<std::int64_t>(ts.players.u32(p, kTreasury)) + ts.players.i16(p, kNetIncome));
        OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} gets {} BC, treasury {}", turn_text(ts.stardate), p,
                           ts.players.i16(p, kNetIncome), static_cast<std::int32_t>(ts.players.u32(p, kTreasury)));
        with_economy(c, [p](Economy& e) { e.player_stats(p); });
        const auto check = [&c, p](Research& r) {
            c.ts.research_shell.players.w32(p, kKnownCost, static_cast<std::int64_t>(r.known_cost(p)));
            if (!r.check_breakthrough(p).has_value()) {
                c.fail("research", "a research completion the original would not leave");
            }
            // The cost of the known technologies is recomputed once more after a completion (the history step and the
            // after-save of a turn with a gained technology read the new value; hypothesis from the turn pairs).
            c.ts.research_shell.players.w32(p, kKnownCost, static_cast<std::int64_t>(r.known_cost(p)));
        };
        if (c.hooks.after_player_research) {
            with_research(c, check);
            if (c.rep.ok) {
                c.hooks.after_player_research(ts, p);
            }
        } else {
            // Every app gained in this check that recomputes the design lists runs the empire's design update inside
            // the gain: with Tactical Combat on, an AI designs its five warship classes (the draws of step 31).
            with_research_designs(c, check);
        }
        if (!c.r.small.fix_economy_step_first) {
            warn_of_shortages(c, p);
        }
    }
    clear_new_ai_ships(ts);
}

// What the running events put into the turn summary (0xEF827, step 48): the flux and an anomaly to every empire, a
// plague, a population boom and a comet to the colony's owner, colonies and stars from the last to the first.
void event_messages(Ctx& c) {
    const TurnState& ts = c.ts;
    const auto running = [&ts](int slot) {
        const int state = ts.events.u8(slot, 1);
        return state == 2 || state == 4 || state == 6;
    };
    if (running(9)) {
        c.message_all(make_message(MessageKind::flux));
    }
    for (int k = ts.num_colonies - 1; k >= 0; --k) {
        const int owner = ts.colonies.i8(k, 0);
        if (owner < 0) {
            continue;
        }
        for (const auto& [slot, note] :
             {std::pair{16, ColonyNote::plague}, std::pair{17, ColonyNote::boom}, std::pair{2, ColonyNote::comet}}) {
            if (running(slot) && ts.events.i16(slot, 3) == k) {
                c.message(owner, colony_message(note, ts.colonies.i16(k, 2)));
            }
        }
    }
    for (int s = ts.num_stars - 1; s >= 0; --s) {
        if (running(25) && ts.events.i16(25, 3) == s) {
            c.message_all(make_message(MessageKind::anomaly).b(2, s));
        }
    }
}

// Step 41: who knows whom, from the colonies and ranges; spies at an empire that is out of contact come home.
void contact_recalc(Ctx& c) {
    with_movement(c, [&c](Movement& m) {
        openmoo2::sim::contact_recalc(c.ts.movement_shell, m);
        return true;
    });
    with_espionage(c, [](Espionage& e) { e.release_lost_contacts(); });
}

// Ship record fields the battle steps read (docs/re/formats/save.md).
constexpr int kShColoniseWord = 0x1C, kShColoniseFlag = 0x24, kShKindByte = 0x11, kShModeByte = 0x64;
constexpr int kShipSlotFree = 5;  // the mode of a slot without a ship
// Buildings of a colony that take part in a battle (tactical_setup.cpp): bases, fighters, missiles, beams, one more.
constexpr std::array<int, 7> kDefenceBuildings{40, 8, 41, 47, 26, 27, 42};

// ---- step 25: the battles, the retreat pass, the star discoveries, eliminated empires (#187) ----
// Effects of source "battles": kind 1 a battle (attacker, defender, star, colony, result), 2 the attack on a beaten
// colony (colony, attacker), 3 the end-of-combat message (star, colony flags, result), 4 a lost building (colony,
// kind), 5 a destroyed colony (colony, cause), 6 a monster's state update (side, x, other), 7 Antaran bookkeeping
// (hull, defence), 8 the beaten guardian of the extra star (empire), 9 an eliminated empire (empire),
// 10 a tactical battle fought by the auto-resolve (no hook), 11 the message of a destroyed colony (planet,
// cause, leader, outpost, owner), 12 an Antaran ship back home (hull), 13 a screen or clip of the colony attack (code:
// 1 bombing results, 2 ground combat, 3 captured technologies, 4 monster clip, 5 planet destroyed; two values),
// 14 a tactical bombardment (not ported: colony).

// A battle changes the relations of two empires, on the battle step's tables.
void battle_relations(Ctx& c, EconomyState& st, int amount, int a, int b, int kind, int star, int flag) {
    TurnState& ts = c.ts;
    std::swap(ts.diplomacy.core.players, st.players);
    std::swap(ts.diplomacy.core.rng, st.rng);
    {
        Diplomacy d(ts.diplomacy, c.r.diplomacy, c.r.research);
        d.relation_event(amount, a, b, kind, star, flag);
    }
    std::swap(ts.diplomacy.core.rng, st.rng);
    std::swap(ts.diplomacy.core.players, st.players);
    for (const auto& e : ts.diplomacy.effects) {
        c.effect("diplomacy", {static_cast<std::int64_t>(e.kind), e.a, e.b});
    }
    ts.diplomacy.effects.clear();
}

// Swaps the battle step's tables (`st`) into a movement shell for one call (as AiFleets' scopes do; the stars are
// copied, the movement shell has the extra map point record).
template <class Fn>
void with_movement_tables(Ctx& c, EconomyState& st, Fn fn) {
    MovementState& m = c.ts.movement_shell;
    const auto swap = [&st, &m] {
        std::swap(st.ships, m.ships);
        std::swap(st.players, m.players);
        std::swap(st.leaders, m.leaders);
        std::swap(st.colonies, m.colonies);
        std::swap(st.planets, m.planets);
        std::swap(st.rng, m.rng);
        std::swap(st.num_ships, m.num_ships);
        std::swap(st.num_colonies, m.num_colonies);
    };
    m.num_stars = c.ts.num_stars;
    m.num_players = c.ts.num_players;
    m.take_stars(st.stars, false);
    swap();
    Movement mv(m, c.r.movement, c.r.leaders);
    fn(mv);
    swap();
    for (const auto& e : m.effects) {
        std::vector<std::int64_t> row{static_cast<std::int64_t>(e.kind)};
        row.insert(row.end(), e.v.begin(), e.v.end());
        c.effect("movement", std::move(row));
        movement_message(c, e);
    }
    m.effects.clear();
}

// Research on the battle step's tables (the player table and the generator are lent for the call).
template <class Fn>
void with_research_tables(Ctx& c, EconomyState& st, Fn fn) {
    ResearchState& r = c.ts.research_shell;
    std::swap(r.players, st.players);
    std::swap(r.rng, st.rng);
    {
        Research res(r, c.r.research);
        fn(res);
    }
    std::swap(r.rng, st.rng);
    std::swap(r.players, st.players);
}

// A technology captured with a colony (0xE4204 on the battle step's tables). The side effects run inside the gain,
// where the original has them: the design refresh and the empire speed and range for most technologies, the star masks
// of every star for four of them, the colony recalculation of the empire (0xE2D72). The rest of the gain follows; its
// Random_research reveal draws after the rolls of the computer's five designs (#410).
void battle_gain_tech(Ctx& c, Ai& ai, ColonyLoss& loss, int player, int app) {
    TurnState& ts = c.ts;
    EconomyState& st = ai.state();
    ResearchState& shell = ts.research_shell;
    OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} captures technology {}", turn_text(ts.stardate), player, app);
    // The player table and the generator are lent to the research shell: the battle step gets them back for each call.
    const auto lent_back = [&shell, &st](const auto& body) {
        const auto swap = [&shell, &st] {
            std::swap(shell.players, st.players);
            std::swap(shell.rng, st.rng);
        };
        swap();
        body();
        swap();
    };
    shell.on_design_lists = [&c, &ts, &st, &lent_back](int p) {
        lent_back([&c, &ts, &st, p] {
            std::swap(ts.players, st.players);
            std::swap(ts.ships, st.ships);
            std::swap(ts.rng, st.rng);
            design_update(c, p);
            std::swap(ts.rng, st.rng);
            std::swap(ts.ships, st.ships);
            std::swap(ts.players, st.players);
            with_movement_tables(c, st, [](Movement& m) { m.update_empires(); });
        });
    };
    shell.on_recalculation = [&c, &ts, &st, &ai, &loss, &lent_back](ResearchEffectKind kind, int p) {
        lent_back([&c, &ts, &st, &ai, &loss, kind, p] {
            if (kind == ResearchEffectKind::all_colonies_update) {
                for (int s = ts.num_stars - 1; s >= 0; --s) {
                    loss.star_masks(s);
                }
            } else if (kind == ResearchEffectKind::recalc_colonies && !c.hooks.battles_alone) {
                ai.player_calculations(p);
            } else if (kind == ResearchEffectKind::reprice_designs) {
                std::swap(ts.players, st.players);
                std::swap(ts.ships, st.ships);
                reprice_person(c, p);
                std::swap(ts.ships, st.ships);
                std::swap(ts.players, st.players);
            }
        });
    };
    bool ok = true;
    with_research_tables(c, st, [player, app, &ok](Research& r) { ok = r.gain_app(player, app); });
    shell.on_design_lists = nullptr;
    shell.on_recalculation = nullptr;
    if (!ok) {
        c.fail("research", "a technology gain the original would not leave");
    }
    for (const auto& e : shell.effects) {
        c.effect("research", {static_cast<std::int64_t>(e.kind), e.player, e.value});
    }
    shell.effects.clear();
}

// The reward of the empire that beats the guardian, on the battle step's tables.
BattleFilm beaten_guardian(Ctx& c, Ai& ai, ColonyLoss& loss, int empire) {
    TurnState& ts = c.ts;
    EconomyState& st = ai.state();
    OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} has beaten the guardian", turn_text(ts.stardate), empire);
    const auto may_get = [&c, &st](int player, int app) {
        bool may = false;
        with_research_tables(c, st, [player, app, &may](Research& r) { may = r.may_get(player, app); });
        return may;
    };
    const auto gain = [&c, &ai, &loss](int player, int app) { battle_gain_tech(c, ai, loss, player, app); };
    const auto with_leader_tables = [&c, &ts, &st, &may_get, &gain](const auto& body) {
        LeaderState& ls = ts.leader_state;
        const auto swap = [&ls, &st] {
            std::swap(ls.players, st.players);
            std::swap(ls.leaders, st.leaders);
            std::swap(ls.ships, st.ships);
            std::swap(ls.stars, st.stars);
            std::swap(ls.rng, st.rng);
        };
        swap();
        ls.tech_gate = [&swap, &may_get](int player, int app) {
            swap();
            const bool may = may_get(player, app);
            swap();
            return may;
        };
        ls.on_effect = [&swap, &gain](const LeaderEffect& e) {
            if (e.kind == LeaderEffectKind::gain_tech) {
                swap();
                gain(e.a, e.b);
                swap();
            }
        };
        Leaders l(ls, c.r.leaders);
        body(l);
        ls.tech_gate = nullptr;
        ls.on_effect = nullptr;
        ls.effects.clear();
        swap();
    };
    GuardianRewardCalls calls;
    calls.officers = [&with_leader_tables](int player) {
        int n = 0;
        with_leader_tables([player, &n](Leaders& l) { n = l.count_kind(player, 0); });
        return n;
    };
    calls.gifts = [&with_leader_tables, &ts](int leader, int player) {
        std::vector<int> brought;
        with_leader_tables([leader, player, &ts, &brought](Leaders& l) {
            l.gift_techs(player, leader);
            for (const LeaderEffect& e : ts.leader_state.effects) {
                if (e.kind == LeaderEffectKind::gain_tech) {
                    brought.push_back(e.b);
                }
            }
        });
        return brought;
    };
    calls.name_gifts = c.r.small.fix_guardian_technologies;
    calls.may_get_tech = may_get;
    calls.gain_tech = gain;
    return guardian_reward(st, empire, ts.prize_ship_name, c.r.leaders.max_per_kind, c.r.research, c.r.design, calls);
}

// 0xF9711: what a roaming monster did in a battle, in its event slot.
void battle_monster_event(const Ctx& c, EconomyState& st, int side, int planet, int winner) {
    if (!c.hooks.battles_alone) {
        int owner = kNoMonsterFix;
        if (c.r.events.fix_monster_news) {  // the news name the empire whose colony is bombed
            const int colony = planet >= 0 ? st.planets.i16(planet, 0) : -1;
            owner = colony >= 0 ? st.colonies.i8(colony, 0) : -1;
        }
        monster_event(st.events, layout_of(st.players), side, planet, winner, owner);
    }
}

// The rule tables of an attack on a colony.
ColonyAttackRules colony_rules(const Ctx& c) {
    return ColonyAttackRules{&c.r.economy, &c.r.combat, &c.r.design, &c.r.ai, &c.r.leaders};
}

// The ships that defend the extra star by hull class: there is always one of class 4, and the loaders of both battles
// (0x4D141, 0x3FEF2) write it into the counter.
std::array<int, 9> home_fleet(TurnState& ts) {
    if (ts.invaders.defense[4] < 1) {
        ts.invaders.defense[4] = 1;
    }
    std::array<int, 9> n{};
    for (std::size_t k = 0; k < n.size(); ++k) {
        n[k] = ts.invaders.defense[k];
    }
    return n;
}

// What the tactical battle and bombardment read besides the battle step's tables.
TacticalCampaign tactical_campaign(const Ctx& c) {
    const TurnState& ts = c.ts;
    TacticalCampaign tc;
    tc.combat = &c.r.combat;
    tc.tactical = &c.r.tactical;
    tc.design = &c.r.design;
    tc.setup = &c.r.tactical_setup;
    tc.num_stars = ts.num_stars;
    tc.num_players = ts.num_players;
    tc.viewer = ts.current_player;
    tc.tactical_off = ts.options.tactical_combat_off;
    tc.stardate = static_cast<int>(ts.stardate);
    tc.settings = ts.tactical_settings;
    tc.pictures = ts.effect_pictures;
    tc.options = ts.tactical_options;
    tc.story_map = ts.story_map;
    for (std::size_t k = 0; k < tc.home_ships.size(); ++k) {
        tc.home_ships[k] = ts.invaders.defense[k];
    }
    return tc;
}

// Bomb and biological hits during a tactical battle: ColonyLoss works on the battle's tables for the call.
ColonyHits battle_colony_hits(ColonyLoss& loss, EconomyState& st) {
    return [&loss, &st](TacticalState& s, BombRecord& rec) {
        const auto swap = [&s, &st] {
            std::swap(st.players, s.combat.players);
            std::swap(st.leaders, s.combat.leaders);
            std::swap(st.ships, s.combat.ship_tab);
            std::swap(st.colonies, s.combat.colony_tab);
            std::swap(st.planets, s.planets);
            std::swap(st.rng, s.combat.rng);
        };
        swap();
        loss.apply_bomb_hits(rec);
        swap();
    };
}

// A battle destroyed an invader ship.
void invader_lost(Ctx& c, int hull, bool at_home) {
    OPENMOO2_LOG_DEBUG("sim", "turn {}: an invader ship of hull class {} is destroyed (at home={})",
                       turn_text(c.ts.stardate), hull, at_home);
    invader_ship_lost(c.ts.invaders, hull, at_home);
    c.effect("battles", {7, hull, at_home ? 1 : 0});
}

// Step 3: one ship of an invader wave.
int place_invader(Ctx& c, int size, int leader, int star);

// The routines of other areas the colony attack calls, on the battle step's tables. `loss` is set by the caller after
// this call (both need each other).
ColonyAttackEnv colony_env(Ctx& c, Ai& ai, AiFleets& fl, EconomyState& st, ColonyLoss*& loss) {
    TurnState& ts = c.ts;
    ColonyAttackEnv e;
    e.stardate = ts.stardate;
    e.colony_calculation = [&ai](int colony) { ai.colony_calculation(colony); };
    e.remove_ship = [&fl](int ship) { fl.remove_campaign_ship(ship); };
    e.officer_pool = [&fl](int l) { fl.officer_to_pool(l); };
    e.officer_remove = [&fl](int l) { fl.officer_dismiss(l); };
    e.relations = [&c, &st](int amount, int a, int b, int kind, int star, int flag) {
        battle_relations(c, st, amount, a, b, kind, star, flag);
    };
    e.make_peace = [&c, &ts, &st](int a, int b) {
        std::swap(ts.diplomacy.core.players, st.players);
        {
            Diplomacy d(ts.diplomacy, c.r.diplomacy, c.r.research);
            d.make_peace(a, b);
        }
        std::swap(ts.diplomacy.core.players, st.players);
    };
    e.may_get_tech = [&c, &st](int player, int app) {
        bool may = false;
        with_research_tables(c, st, [player, app, &may](Research& r) { may = r.may_get(player, app); });
        return may;
    };
    e.gain_tech = [&c, &ai, &loss](int player, int app) {
        if (loss != nullptr) {
            battle_gain_tech(c, ai, *loss, player, app);
        }
    };
    e.range_ok = [&c, &st](int star, int player, int range) {
        bool ok = false;
        with_movement_tables(c, st, [&](Movement& m) { ok = m.range_ok(star, player, range); });
        return ok;
    };
    e.recompute_etas = [&c, &st](int skip, bool jumps_too) {
        with_movement_tables(c, st, [&c, skip, jumps_too](Movement& m) {
            if (!m.recompute_etas(skip, jumps_too)) {
                c.fail("movement", "a trip loop the original would not leave");
            }
        });
    };
    e.tactical_bombardment = [&c, &ts, &st](const std::vector<int>& fleet, int, BombRecord& rec) {
        const auto report = [&c, &rec] {
            c.effect("battles", {14, bombed_colony(rec), rec[2], rec[3] | rec[4] << 8, rec[5], rec[6] | rec[7] << 8});
        };
        if (c.hooks.tactical_bombardment) {
            c.hooks.tactical_bombardment(ts, st, fleet, rec);
            report();
            return;
        }
        TacticalCampaignEnv te;
        const Movement mv(ts.movement_shell, c.r.movement, c.r.leaders);
        te.in_nebula = [&mv](int x, int y) { return mv.in_nebula(x, y); };
        te.nebula_by_star_mark = c.r.movement.fix_nebula_mark;
        const std::string why = tactical_bombardment(st, fleet, rec, tactical_campaign(c), te);
        if (!why.empty()) {
            ts.notes.emplace_back("the tactical bombardment of colony " + std::to_string(bombed_colony(rec)) +
                                  " stopped without hits: " + why);
        }
        report();
    };
    e.human_choice = [&c, &ts, &st](const ColonyChoice& q) {
        const int choice = c.hooks.colony_choice ? c.hooks.colony_choice(ts, st, q) : -1;
        OPENMOO2_LOG_DEBUG("sim", "turn {}: the player's choice at a beaten colony: {} (asked={})",
                           turn_text(ts.stardate), choice, static_cast<bool>(c.hooks.colony_choice));
        return choice;
    };
    if (c.hooks.colony_bombing) {
        e.human_bombing = [&c, &ts, &st](const ColonyChoice& q, const ColonyBombing& bombing) {
            return c.hooks.colony_bombing(ts, st, q, bombing);
        };
    }
    e.message = [&c](int planet, int cause, int leader, int outpost, int owner) {
        OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} loses its colony on planet {} (cause {}, outpost={}, leader {})",
                           turn_text(c.ts.stardate), owner, planet, cause, outpost, leader);
        c.effect("battles", {11, planet, cause, leader, outpost, owner});
        constexpr int kLeft = 3;  // its people have gone, nobody has taken it from them
        if (cause != kLeft && outpost == 0) {
            c.count(MapCountKind::colony_lost, owner, -1, -1, planet);
        }
        c.message(owner, make_message(MessageKind::colony_lost).w(2, planet).w(4, cause).w(6, leader).b(8, outpost));
    };
    e.taken = [&c](int before, int after, int planet) {
        c.count(MapCountKind::colony_lost, before, after, -1, planet);
    };
    e.rising = [&c, &st](int colony, int rebels, int fighters, bool won, int owner, int lost) {
        OPENMOO2_LOG_DEBUG("sim",
                           "turn {}: rising at colony {} of empire {}: {} fighters for empire {}, won={}, lost {}",
                           turn_text(c.ts.stardate), colony, owner, fighters, rebels, won, lost);
        c.effect("ground", {colony, rebels, fighters, won ? 1 : 0});
        // Both empires get the record (the colony's owner and the rebels' empire).
        const int planet = st.colonies.i16(colony, 2);  // the step works on the lent tables
        const Message m = rising_message(planet, rebels, fighters, lost);
        c.message(owner, m);
        c.message(rebels, m);
    };
    e.mind_taken = [&c, &st](int colony, int before, int after) {
        c.effect(kMindTaken, {st.colonies.i16(colony, 2), before, after});
    };
    e.leader_lost = [&c](int leader, int owner, int planet) { c.effect(kLeaderLost, {planet, owner, leader}); };
    e.planet_destroyed = [&c](int planet, int owner, int attacker) {
        c.effect(kPlanetDestroyed, {planet, owner, attacker});
    };
    e.monster_update = [&c, &st](int side, int x, int other) {
        c.effect("battles", {6, side, x, other});
        battle_monster_event(c, st, side, x, other);
    };
    e.antaran_restock = [&c](int hull) {
        invader_ship_home(c.ts.invaders, hull);
        c.effect("battles", {12, hull});
    };
    const auto replay = std::make_shared<InvasionResult>();
    e.ground_replay = [replay](const InvasionResult& r) { *replay = r; };
    const auto bombed = std::make_shared<BombRecord>();
    e.bomb_replay = [bombed](const BombRecord& r) { *bombed = r; };
    e.techs_replay = [&c, &ts, &st](int colony, int attacker, const InvasionResult& r) {
        if (c.hooks.techs_captured) {
            c.hooks.techs_captured(ts, st, colony, attacker, {r.techs.begin(), r.techs.begin() + r.tech_count});
        }
    };
    e.screen = [&c, &ts, &st, replay, bombed](const char* what, int a, int b) {
        const std::string w = what;
        if (w == "bombing" && c.hooks.colony_bombed) {
            c.hooks.colony_bombed(ts, st, a, b, *bombed);
        }
        if (w == "ground" && c.hooks.invasion_shown) {
            c.hooks.invasion_shown(ts, st, a, b, st.colonies.i8(a, 0) == b, *replay);
        }
        if (c.hooks.battle_film && (w == "monster_clip" || w == "planet_destroyed_clip")) {
            const bool monster = w == "monster_clip";
            c.hooks.battle_film(
                ts, st,
                BattleFilm{.kind = monster ? BattleFilm::Kind::colony_devoured : BattleFilm::Kind::planet_destroyed,
                           .empire = monster ? st.colonies.i8(a, 0) : b});
        }
        const int code = w == "bombing"         ? 1
                         : w == "ground"        ? 2
                         : w == "captured_tech" ? 3
                         : w == "monster_clip"  ? 4
                                                : 5;
        c.effect("battles", {13, code, a, b});
    };
    return e;
}

// The fleet planner and the colony losses on the loop's tables, for every step but the battles.
// The same with the planner they work on.
void with_ai_fleets(Ctx& c, const std::function<void(Ai&, AiFleets&, ColonyLoss&)>& fn) {
    TurnState& ts = c.ts;
    with_ai(c, [&c, &ts, &fn](Ai& ai) {
        EconomyState& st = ai.state();
        const AiFleetEnv env = fleet_env(c);
        ts.movement_shell.restrict_mode = ts.diplomacy.flux_state;
        AiFleets fl(ai, ts.movement_shell, c.r.movement, c.r.leaders, ts.ai_fleet_data, env);
        ColonyLoss* loss_ptr = nullptr;
        const ColonyAttackRules rules = colony_rules(c);
        const ColonyAttackEnv cae = colony_env(c, ai, fl, st, loss_ptr);
        ColonyLoss loss(st, rules, cae);
        loss_ptr = &loss;
        fn(ai, fl, loss);
    });
}

void with_fleets(Ctx& c, const std::function<void(AiFleets&, ColonyLoss&)>& fn) {
    with_ai_fleets(c, [&fn](Ai&, AiFleets& fl, ColonyLoss& loss) { fn(fl, loss); });
}

int place_invader(Ctx& c, int size, int leader, int star) {
    const int level = c.r.small.invaders.crew_level;
    const int experience = c.r.small.crew_level_start[static_cast<std::size_t>(level)] + 1;
    const auto design = invader_design(layout_of(c.ts.players), size, c.ts.difficulty,
                                       c.ts.invader_names.at(static_cast<std::size_t>(size)), &c.r.design,
                                       c.r.small.fix_invader_bomb_arc);
    int slot = -1;
    with_fleets(c,
                [&](AiFleets& fl, ColonyLoss&) { slot = fl.invader_arrives(design, leader, star, level, experience); });
    OPENMOO2_LOG_DEBUG("sim", "turn {}: an invader ship of size {} arrives at star {}: ship {}",
                       turn_text(c.ts.stardate), size, star, slot);
    return slot;
}

void with_event_fleets(Ctx& c, const std::function<void(AiFleets&, ColonyLoss&)>& fn) {
    TurnState& ts = c.ts;
    {
        EventLendBack back(ts);
        with_fleets(c, fn);
    }
    // A monster may have raised the ship count.
    ts.event_world.num_ships = ts.num_ships;
    ts.event_world.num_colonies = ts.num_colonies;
}

// The tactical battle with AUTO on the tables of the battle step (see run_tactical_battle); `rounds` gets how many it
// took.
std::optional<int> tactical_auto(Ctx& c, Ai& ai, AiFleets& fl, EconomyState& st, BattleFight& f, std::string* why,
                                 int* rounds = nullptr) {
    TurnState& ts = c.ts;
    if (f.star == ts.num_stars && c.hooks.battle_film) {
        c.hooks.battle_film(ts, st, BattleFilm{.kind = BattleFilm::Kind::invaders_home, .empire = f.attacker});
    }
    const TacticalCampaign tc = tactical_campaign(c);
    TacticalCampaignEnv env;
    set_screen_texts(env, ts.planet_names, ts.base_names);
    const Movement mv(ts.movement_shell, c.r.movement, c.r.leaders);
    env.in_nebula = [&mv](int x, int y) { return mv.in_nebula(x, y); };
    env.nebula_by_star_mark = c.r.movement.fix_nebula_mark;
    env.remove_ship = [&fl](int ship) { fl.remove_campaign_ship(ship); };
    env.officer_pool = [&fl](int l) { fl.officer_to_pool(l); };
    env.officer_remove = [&fl](int l) { fl.officer_dismiss(l); };
    env.relations = [&c, &st](int amount, int a, int b, int kind, int star, int flag) {
        battle_relations(c, st, amount, a, b, kind, star, flag);
    };
    env.experience = [&c, &ts, &st](int player, int leader, int amount) {
        LeaderState& ls = ts.leader_state;
        std::swap(ls.players, st.players);
        std::swap(ls.leaders, st.leaders);
        std::swap(ls.ships, st.ships);
        std::swap(ls.stars, st.stars);
        std::swap(ls.rng, st.rng);
        Leaders(ls, c.r.leaders).add_experience(player, leader, amount);
        std::swap(ls.rng, st.rng);
        std::swap(ls.stars, st.stars);
        std::swap(ls.ships, st.ships);
        std::swap(ls.leaders, st.leaders);
        std::swap(ls.players, st.players);
    };
    ColonyLoss* loss_ptr = nullptr;
    const ColonyAttackRules rules = colony_rules(c);
    const ColonyAttackEnv cae = colony_env(c, ai, fl, st, loss_ptr);
    ColonyLoss loss(st, rules, cae);
    loss_ptr = &loss;
    env.bio_penalty = [&loss](int attacker, int star, int lost) { loss.biological_penalty(attacker, star, lost); };
    env.building_lost = [&c, &loss](int colony, int kind) {
        c.effect("battles", {4, colony, kind});
        loss.remove_building(colony, kind);
    };
    env.destroy_colony = [&c, &loss](int colony) {
        c.effect("battles", {5, colony, 1});
        loss.destroy_colony(colony, 1);
    };
    env.monster = [&c, &st](int side, int x, int other) {
        c.effect("battles", {6, side, other});
        battle_monster_event(c, st, side, x, other);
    };
    env.antaran = [&c](int hull, bool defence) { invader_lost(c, hull, defence); };
    TacticalSetup setup = tactical_setup(st, f, tc, env);
    setup.colony_hits = battle_colony_hits(loss, st);
    setup.state.side_mode = ts.tactical_side_modes;
    // The set-up writes the fighters' weapons of its two sides (never 0); the others stay as the last battle left them.
    CombatState& weapons = setup.state.combat;
    for (std::size_t k = 0; k < weapons.fighter_beam_weapon.size(); ++k) {
        if (weapons.fighter_beam_weapon[k] == 0) {
            weapons.fighter_beam_weapon[k] = ts.tactical_fighter_beam[k];
            weapons.fighter_bomb_weapon[k] = ts.tactical_fighter_bomb[k];
        }
    }
    if (!setup.unsupported.empty()) {
        if (why != nullptr) {
            *why = setup.unsupported;
        }
        return std::nullopt;
    }
    if (c.hooks.tactical_probe && !c.hooks.tactical_probe(ts, setup, 0)) {
        if (why != nullptr) {
            *why = "stopped by the probe";
        }
        return std::nullopt;
    }
    // The fight: on the screen of the program, or played here with AUTO for both sides.
    const int first_round = setup.state.round;
    int result = setup.result;
    bool played_on_screen = false;
    int unseen = 0;  // ships of the attacker that the set-up has taken out already
    for (int i = 1; i < setup.state.combat.count; ++i) {
        unseen += setup.state.combat.ships.u8(i, sf::removed) != 0 &&
                          setup.state.combat.ships.u8(i, sf::owner) == setup.state.combat.attacker_player
                      ? 1
                      : 0;
    }
    if (setup.screen && result == 0) {  // the winner check before the loop may end it at once
        if (c.hooks.tactical_play) {
            const std::optional<int> played = c.hooks.tactical_play(ts, setup);
            if (!played || *played == 0) {
                if (why != nullptr) {
                    *why = "the battle on the screen did not end";
                }
                return std::nullopt;
            }
            result = *played;
            played_on_screen = true;
        } else {
            TacticalBattle battle(setup.state, *tc.combat, *tc.tactical, tc.pictures, tc.options);
            battle.on_colony_hits(setup.colony_hits);
            const TacticalBattle::Outcome out = battle.play(1000);
            if (!battle.unsupported().empty() || out.result == 0) {
                if (why != nullptr) {
                    *why = battle.unsupported().empty() ? std::string{"the battle did not end"} : battle.unsupported();
                }
                return std::nullopt;
            }
            result = out.result;
        }
    }
    if (rounds != nullptr) {
        *rounds = std::max(setup.state.round - first_round, 0);
    }
    if (c.hooks.tactical_probe && !c.hooks.tactical_probe(ts, setup, 1)) {
        if (why != nullptr) {
            *why = "stopped by the probe";
        }
        return std::nullopt;
    }
    // The aftermath on the campaign tables: ships, officers, relations, experience.
    ts.tactical_side_modes = setup.state.side_mode;
    // The options panel's switches stay for the next battle.
    ts.tactical_settings.speed = setup.state.super_fast;
    ts.tactical_settings.impact_warning = setup.state.impact_test;
    ts.tactical_settings.shields = setup.state.saved_cc;
    ts.tactical_fighter_beam = setup.state.combat.fighter_beam_weapon;
    ts.tactical_fighter_bomb = setup.state.combat.fighter_bomb_weapon;
    if (f.star == ts.num_stars) {
        (void)home_fleet(ts);  // the set-up (0x4D141) writes the ship it adds into the counter
    }
    const int r = tactical_end_of_combat(st, setup, f, result, tc, env);
    // The mines can have taken ships without a battle behind it: no window has told their owner (#2892).
    const bool mines_alone = !played_on_screen && unseen > 0 && c.hooks.tactical_play;
    if ((played_on_screen || mines_alone) && c.hooks.tactical_report) {
        c.hooks.tactical_report(st, setup.state.combat, f.star, r, unseen, played_on_screen);
    }
    if (!setup.fault.empty()) {
        ts.notes.emplace_back("tactical battle at star " + std::to_string(f.star) + ": " + setup.fault);
    }
    f.fa = setup.attackers;  // the routine's fleet arrays, sorted as the original leaves them
    f.fd = setup.defenders;
    return r;
}

// Whom a ship fought against last in this turn, and whether that was a battle: nobody fights for a place without ships
// and defences.
struct LastFoe {
    int side = -1;
    bool fought = false;
};

// A pass that sends ships home (step 25 after the battles, the recall of step 29). The move order of a withdrawing
// group with a colony or outpost ship (kind 1 or 4) also clears their target planet (0xA1C0D; the movement port only
// reports it), as AiFleets::set_destination does.
// A ship without a place to go is lost: to the side in `beaten_by` (by ship), else to nobody.
template <class Pass>
void withdraw(Ctx& c, Pass pass, const std::map<int, LastFoe>& beaten_by = {}) {
    RecordTable& ships = c.ts.ships;
    std::vector<int> there;  // the empires' ships, for the counts of a campaign
    for (int i = 0; c.ts.counts_for_campaign && i < c.ts.num_ships; ++i) {
        if (ships.u8(i, kShModeByte) != kShipSlotFree && layout_of(c.ts.players).empire(ships.i8(i, kShipOwnerField))) {
            there.push_back(i);
        }
    }
    std::vector<std::pair<int, int>> waiting;  // (ship, mode before)
    for (int i = 0; i < c.ts.num_ships; ++i) {
        const int kind = ships.u8(i, kShKindByte);
        if (kind == 1 || kind == 4) {
            waiting.emplace_back(i, ships.u8(i, kShModeByte));
        }
    }
    OPENMOO2_LOG_TRACE("sim", "turn {} step {}: withdrawal pass, {} colony and outpost ships", turn_text(c.ts.stardate),
                       c.step, waiting.size());
    if (!with_movement(c, pass)) {
        c.fail("movement", "a trip loop the original would not leave");
    }
    for (const int i : there) {
        if (ships.u8(i, kShModeByte) == kShipSlotFree) {
            const auto by = beaten_by.find(i);
            const LastFoe foe = by == beaten_by.end() ? LastFoe{} : by->second;
            c.count(MapCountKind::ship_lost, ships.i8(i, kShipOwnerField), foe.side, warship_class(ships, i), -1,
                    foe.fought);
        }
    }
    for (const auto& [i, before] : waiting) {
        const int mode = ships.u8(i, kShModeByte);
        if (mode != before && mode <= 2) {
            ships.w16(i, kShColoniseWord, 0xFFFF);
            ships.w16(i, kShColoniseFlag, 0);
        }
    }
}

// Counts the battles of a turn for the map of a campaign, whoever fights them and however: it looks at the ships before
// a battle and after its result is in the tables.
class BattleTally {
public:
    BattleTally(Ctx& c, EconomyState& st, std::map<int, LastFoe>& beaten_by) : c_(c), st_(st), beaten_by_(beaten_by) {}

    // Fights the battle by `fight` and gives its result back.
    int around(const BattleFight& f, const std::function<int()>& fight) {
        struct Ship {
            int slot, owner, hull;
        };
        std::vector<Ship> before;
        for (const auto* fleet : {&f.fa, &f.fd}) {
            for (const int s : *fleet) {
                before.push_back({s, st_.ships.i8(s, kShipOwnerField), warship_class(st_.ships, s)});
            }
        }
        const bool home = f.star == c_.ts.num_stars;
        std::array<int, kWarships> guards = home ? home_guards() : std::array<int, kWarships>{};
        guards[4] = home ? std::max(guards[4], 1) : 0;  // there is always one of this class (home_fleet)
        const bool defended = home || can_defend(f);
        const int result = fight();
        const int won = s16(result);
        const bool fought = won <= 0 || defended;  // nobody fought for a place without ships and defences: no battle
        for (const Ship& s : before) {
            const int owner = st_.ships.i8(s.slot, kShipOwnerField);
            const bool gone = st_.ships.u8(s.slot, kShModeByte) == kShipSlotFree;
            if (gone || owner != s.owner) {  // shot down, or taken by the other side
                c_.count(MapCountKind::ship_lost, s.owner, other(f, s.owner), s.hull, -1, fought);
            }
            if (gone) {
                beaten_by_.erase(s.slot);
            } else {
                beaten_by_[s.slot] = {.side = other(f, owner), .fought = fought};
            }
        }
        if (home) {
            const std::array<int, kWarships> left = home_guards();
            for (std::size_t k = 0; k < left.size(); ++k) {
                for (int n = left[k]; n < guards[k]; ++n) {
                    c_.count(MapCountKind::ship_lost, f.defender, f.attacker, static_cast<int>(k));
                }
            }
        }
        // A guardian that ran out of rounds can attack again. Only the Remake tally treats this as a draw (#2589).
        // Without the switch the guardian falls to the defender right after the count (guardian_beaten): a victory.
        constexpr int kTrip = 0x65;
        const bool held_out = won < 0 && c_.r.combat.fix_guardian_must_fall &&
                              layout_of(st_.players).is(SpecialOwner::guardian, f.attacker) &&
                              std::ranges::any_of(
                                  f.fa,
                                  [&](int slot) {
                                      return st_.ships.i8(slot, kShipOwnerField) == f.attacker &&
                                             st_.ships.u8(slot, kShModeByte) == 0 &&
                                             st_.ships.u16(slot, kTrip) == f.star;
                                  });
        if (won < 0 && !held_out) {
            c_.count(MapCountKind::battle_won, f.defender, f.attacker, f.star);
        } else if (won > 0 && fought) {
            c_.count(MapCountKind::battle_won, f.attacker, f.defender, f.star);
        } else if (won == 0 || held_out) {
            c_.count(MapCountKind::battle_drawn, f.attacker, f.defender, f.star);
        }
        return result;
    }
    // A ship that goes with a lost battle: unarmed and alone, or caught by a hyperspace flux.
    void goes(int ship) {
        const auto by = beaten_by_.find(ship);
        const LastFoe foe = by == beaten_by_.end() ? LastFoe{} : by->second;
        c_.count(MapCountKind::ship_lost, st_.ships.i8(ship, kShipOwnerField), foe.side, warship_class(st_.ships, ship),
                 -1, foe.fought);
    }

private:
    static constexpr std::size_t kWarships = 6;  // hull classes of ships

    static int other(const BattleFight& f, int side) { return side == f.attacker ? f.defender : f.attacker; }
    // The invaders' ships at their home, which have no records.
    [[nodiscard]] std::array<int, kWarships> home_guards() const {
        std::array<int, kWarships> n{};
        for (std::size_t k = 0; k < n.size(); ++k) {
            n[k] = c_.ts.invaders.defense[k];
        }
        return n;
    }
    // Whether the attacked side has a warship there, or the colony a building that fights: the rule by which the
    // tactical battle opens its screen or not.
    [[nodiscard]] bool can_defend(const BattleFight& f) const {
        if (std::ranges::any_of(f.fd, [this](int s) { return st_.ships.u8(s, kShKindByte) == 0; })) {
            return true;
        }
        constexpr int kBuildingsAt = 0x136;
        return f.colony >= 0 && std::ranges::any_of(kDefenceBuildings, [&](int id) {
                   return st_.colonies.u8(f.colony, kBuildingsAt + id) != 0;
               });
    }

    Ctx& c_;
    EconomyState& st_;
    std::map<int, LastFoe>& beaten_by_;
};

// The tables of the battle step are at home in the turn's state as long as this lives, for whoever only looks at them.
class TablesAtHome {
public:
    TablesAtHome(TurnState& ts, EconomyState& st) : ts_(ts), st_(st) { swap(); }
    TablesAtHome(const TablesAtHome&) = delete;
    TablesAtHome& operator=(const TablesAtHome&) = delete;
    ~TablesAtHome() { swap(); }

private:
    void swap() noexcept {
        std::swap(ts_.colonies, st_.colonies);
        std::swap(ts_.planets, st_.planets);
        std::swap(ts_.stars, st_.stars);
        std::swap(ts_.leaders, st_.leaders);
        std::swap(ts_.players, st_.players);
        std::swap(ts_.events, st_.events);
        std::swap(ts_.ships, st_.ships);
        std::swap(ts_.num_colonies, st_.num_colonies);  // the step may have raised them
        std::swap(ts_.num_ships, st_.num_ships);
    }
    TurnState& ts_;
    EconomyState& st_;
};

// Empires without a colony leave the game, with a story in the news; returns how many. `after_events`: the second look
// of the turn (opt.turn.beaten_at_once), when the events are over and the news slot takes its last state itself. It
// spares whoever has a colony ship where it can settle at once: the look after the next battles decides then. `later`:
// empires (one bit each) that are not judged in this call.
int eliminate_beaten(Ctx& c, bool after_events, int later = 0) {
    TurnState& ts = c.ts;
    int beaten = 0;
    with_ai(c, [&c, &ts, &beaten, after_events, later](Ai& ai) {
        BattleEnv be;
        be.eliminate = [&c, &ts, &ai, &beaten, after_events, later](int empire) {
            if (((later >> empire) & 1) != 0) {
                return;
            }
            if (after_events) {
                bool settles = false;
                if (ai.state().players.u8(empire, kCtl) != kHumanCtl) {
                    settles = ai.colony_ship_has_place(empire, ts.num_stars);
                } else {
                    Lend home;
                    lend_economy(home, ts);
                    settles = colony_ship_has_place(ts, c.r, static_cast<PlayerId>(empire));
                }
                if (settles) {
                    OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} has no colony left, but a colony ship at its goal",
                                       turn_text(ts.stardate), empire);
                    return;
                }
            }
            ++beaten;
            OPENMOO2_LOG_INFO("sim", "turn {}: empire {} is eliminated: no colony left", turn_text(ts.stardate),
                              empire);
            c.effect("battles", {kBattleEffectBeaten, empire});
            if (c.hooks.battles_alone) {
                return;
            }
            Lend back;  // the loop's tables come back from the economy shell for the elimination
            lend_economy(back, ts);
            ts.rng = ts.economy_shell.rng;
            with_endgame(c, [empire](Endgame& body) { body.empire_eliminate(empire); });
            constexpr int kNewsSlot = 29;  // event slot: empire, state 1 (news)
            // One that fell in the battles of this turn keeps the slot; the news name the others from the effects.
            if (!after_events || ts.events.u8(kNewsSlot, 1) != ev_done_news) {
                ts.events.w8(kNewsSlot, 0, empire);
                ts.events.w8(kNewsSlot, 1, after_events ? ev_done_news : ev_new);
            }
            ts.economy_shell.rng = ts.rng;
        };
        BattleSearch bs(ai.state(), ts.num_stars, ts.options.tactical_combat_off, ts.game_mode, be);
        bs.eliminated_players();
    });
    return beaten;
}

// Step 25: find the battles star by star and fight them (BattleSearch asks through BattleEnv), send the losers home,
// the discoveries at stars reached, then the empires that have nothing left.
void battle_step(Ctx& c) {
    TurnState& ts = c.ts;
    StarPresence presence;
    std::map<int, LastFoe> beaten_by;  // by ship
    with_ai(c, [&c, &ts, &presence, &beaten_by](Ai& ai) {
        EconomyState& st = ai.state();
        AiFleetEnv env = fleet_env(c);
        ts.movement_shell.restrict_mode = ts.diplomacy.flux_state;
        AiFleets fl(ai, ts.movement_shell, c.r.movement, c.r.leaders, ts.ai_fleet_data, env);
        const bool flux = ts.diplomacy.flux_state == 2 || ts.diplomacy.flux_state == 4 || ts.diplomacy.flux_state == 6;
        // What a battle resolved at once (Tactical Combat off) calls.
        CampaignCombatEnv ce;
        ce.remove_ship = [&fl](int ship) { fl.remove_campaign_ship(ship); };
        ce.officer_pool = [&fl](int l) { fl.officer_to_pool(l); };
        ce.officer_remove = [&fl](int l) { fl.officer_dismiss(l); };
        ce.relations = [&c, &st](int amount, int a, int b, int kind, int star, int flag) {
            battle_relations(c, st, amount, a, b, kind, star, flag);
        };
        ce.refresh_ship = [&ai](int ship) { ai.refresh_strategic_ship(ship); };
        ce.design_structure = [&ai](int ship) { return ai.ship_design_structure(ship); };
        ce.officer_level = [&ai](int l) { return ai.economy().officer_level(l); };
        ColonyLoss* loss_ptr = nullptr;
        const ColonyAttackRules rules = colony_rules(c);
        const ColonyAttackEnv cae = colony_env(c, ai, fl, st, loss_ptr);
        ColonyLoss loss(st, rules, cae);
        loss_ptr = &loss;
        ce.building_lost = [&c, &loss](int colony, int kind) {
            c.effect("battles", {4, colony, kind});
            loss.remove_building(colony, kind);
        };
        ce.message = [&c](int, int, int star, int flags, int result) { c.effect("battles", {3, star, flags, result}); };
        const auto summary = std::make_shared<std::optional<CombatSummary>>();
        ce.summary = [summary](const CombatSummary& s) { *summary = s; };
        ce.destroy_colony = [&c, &loss](int colony) {
            c.effect("battles", {5, colony, 1});
            loss.destroy_colony(colony, 1);
        };
        ce.monster = [&c, &st](int side, int x, int other) {
            c.effect("battles", {6, side, other});
            battle_monster_event(c, st, side, x, other);
        };
        ce.antaran = [&c](int hull, bool defence) { invader_lost(c, hull, defence); };
        ce.home_ships = [&ts] { return home_fleet(ts); };
        // What the search for battles asks: strengths, the player's decisions, and the fights themselves.
        BattleEnv be;
        be.strength = [&ai](int ship, int foe) { return ai.strength_now(ship, foe, false); };
        be.bomb_strengths = [&ai](int ship) { return ai.bomb_strengths_now(ship); };
        be.orbital_base = [&ai](int col, int p) { return ai.orbital_base(col, p); };
        be.ground_defence = [&ai](int col, int p) { return ai.planet_defence(col, p); };
        be.colony_value = [&fl](int col, int p) { return fl.target_colony_value(col, p); };
        be.remove_ship = ce.remove_ship;
        be.officer_pool = ce.officer_pool;
        be.officer_remove = ce.officer_remove;
        be.flux_running = [flux] { return flux; };
        be.human_target = [&c, &ts, &st](int star, int human) {
            return c.hooks.battle_target ? c.hooks.battle_target(ts, st, star, human) : std::pair<int, int>{-1, -1};
        };
        be.monster_popup = [&c, &ts, &st](int human, int star) {
            return c.hooks.monster_demand ? c.hooks.monster_demand(ts, st, star, human) : -1;
        };
        be.send_ship = [&fl](int ship, int star) { fl.send_campaign_ship(ship, star); };
        int rounds = 0;  // of the last battle
        be.begins = [&c, &ts, &st](const BattleFight& f) {
            if (c.hooks.battle_begins) {
                const TablesAtHome home(ts, st);
                c.hooks.battle_begins(ts, f);
            }
        };
        be.fought = [&c, &ts, &st, &rounds](const BattleFight& f) {
            if (c.hooks.battle_fought) {
                const TablesAtHome home(ts, st);
                c.hooks.battle_fought(ts, f, rounds);
            }
        };
        const auto strategic = [&c, &ts, &st, ce, summary, &rounds](const BattleFight& f) {
            summary->reset();
            rounds = 0;
            const int r = campaign_strategic_combat(st, f, ts.num_stars, ts.options.tactical_combat_off, c.r.combat,
                                                    c.r.design, ce, &rounds);
            OPENMOO2_LOG_DEBUG("sim",
                               "turn {}: battle at star {} colony {}: {} attacks {}, resolved at once, result {}",
                               turn_text(ts.stardate), f.star, f.colony, f.attacker, f.defender, r);
            c.effect("battles", {1, f.attacker, f.defender, f.star, f.colony, r});
            return r;
        };
        be.force_strategic = c.hooks.force_strategic;
        be.strategic = strategic;
        be.attacked = [&c, &ts, &st](int attacker, int defender, int colony, int star) {
            if (c.hooks.battle_attacked) {
                c.hooks.battle_attacked(ts, st, attacker, defender, colony, star);
            }
        };
        be.speech = [&c, &ts, &st](int attacker, int defender, int message) {
            return c.hooks.battle_speech ? c.hooks.battle_speech(ts, st, attacker, defender, message) : 0;
        };
        be.noncombat_lost = [&c, &ts, &st](int owner) {
            if (c.hooks.noncombat_lost) {
                c.hooks.noncombat_lost(ts, st, owner);
            }
        };
        be.auto_battle_done = [&c, &ts, &st, summary](const BattleFight&, int) {
            if (summary->has_value() && c.hooks.battle_summary) {
                c.hooks.battle_summary(ts, st, **summary);
            }
            summary->reset();
        };
        be.tactical = [&c, &ts, &st, &ai, &fl, strategic, summary, &rounds](BattleFight& f) {
            rounds = 0;
            if (c.hooks.tactical_battle) {
                const int r = c.hooks.tactical_battle(ts, st, f);
                OPENMOO2_LOG_DEBUG(
                    "sim", "turn {}: battle at star {} colony {}: {} attacks {}, fought by a hook, result {} ({})",
                    turn_text(ts.stardate), f.star, f.colony, f.attacker, f.defender, r, winner_words(r));
                c.effect("battles", {1, f.attacker, f.defender, f.star, f.colony, r});
                return r;
            }
            std::string why;
            if (const auto r = tactical_auto(c, ai, fl, st, f, &why, &rounds)) {
                OPENMOO2_LOG_DEBUG(
                    "sim", "turn {}: battle at star {} colony {}: {} attacks {}, tactical, result {} ({})",
                    turn_text(ts.stardate), f.star, f.colony, f.attacker, f.defender, *r, winner_words(*r));
                c.effect("battles", {1, f.attacker, f.defender, f.star, f.colony, *r});
                return *r;
            }
            OPENMOO2_LOG_WARN("sim", "turn {}: tactical battle at star {} not possible ({}), it is resolved at once",
                              turn_text(ts.stardate), f.star, why);
            c.effect("battles", {10, f.attacker, f.defender, f.star});
            ts.notes.emplace_back("a tactical battle at star " + std::to_string(f.star) +
                                  " was fought by the auto-resolve (" + why + ")");
            const int result = strategic(f);
            if (summary->has_value() && c.hooks.fallback_report) {
                c.hooks.fallback_report(st, **summary);
            }
            summary->reset();
            return result;
        };
        be.colony_beaten = [&c, &ts, &st, &rules, &cae, &ce](const std::vector<int>& fleet, int colony,
                                                             BattlePresence& step_tables, int star) {
            OPENMOO2_LOG_DEBUG("sim", "turn {}: colony {} at star {} is beaten, attack with the ships [{}]",
                               turn_text(ts.stardate), colony, star, joined(fleet));
            c.effect("battles", {2, colony, fleet.empty() ? -1 : st.ships.i8(fleet.front(), 0x63)});
            ColonyAttack attack(st, rules, cae, ce, ts.num_stars, ts.options.tactical_combat_off);
            attack.run(fleet, static_cast<int>(fleet.size()), colony, step_tables, star);
        };
        be.orion_leader = [&c, &ts, &st, &ai, &loss](int empire) {
            c.effect("battles", {8, empire});
            if (c.hooks.battles_alone) {
                return;
            }
            const BattleFilm film = beaten_guardian(c, ai, loss, empire);
            constexpr int kPlayerControl = 0x28, kHuman = 100;
            if (c.hooks.battle_film && st.players.u8(empire, kPlayerControl) == kHuman) {
                c.hooks.battle_film(ts, st, film);
            }
        };
        BattleTally tally(c, st, beaten_by);
        if (ts.counts_for_campaign) {
            be.strategic = [&tally, fight = be.strategic](const BattleFight& f) {
                return tally.around(f, [&] { return fight(f); });
            };
            be.tactical = [&tally, fight = be.tactical](BattleFight& f) {
                const BattleFight start = f;  // the battle sorts its lists
                return tally.around(start, [&] { return fight(f); });
            };
            be.remove_ship = [&tally, remove = be.remove_ship](int ship) {
                tally.goes(ship);
                remove(ship);
            };
        }
        BattleSearch bs(st, ts.num_stars, ts.options.tactical_combat_off, ts.game_mode, be);
        bs.interesting = &ts.interesting;
        bs.current_player = &ts.current_player;
        bs.attacker_in_front = ts.people_equal;
        bs.fix_lost_colony_retreat = c.r.combat.fix_lost_colony_retreat;
        bs.fix_guardian_must_fall = c.r.combat.fix_guardian_must_fall;
        bs.fix_strong_ships = c.r.ai.fix_strong_ships;
        bs.fix_plan_owner = c.r.ai.fix_plan_owner;
        bs.run();
        // The star discoveries read the presence marks as the battles left them.
        const auto n = static_cast<std::size_t>(std::max(ts.num_stars, 0));
        presence.ship.assign(n, {});
        presence.monsters.assign(n, 0);
        const auto empires = static_cast<std::size_t>(layout_of(st.players).slots);
        for (std::size_t s = 0; s < n && s < bs.presence.player.size(); ++s) {
            for (std::size_t e = 0; e < empires; ++e) {
                presence.ship[s][e] = bs.presence.player[s][e * kBattlePresenceBytes + 6];
            }
            presence.monsters[s] = bs.presence.nonplayer[s];
        }
    });
    withdraw(c, [](Movement& m) { return m.retreat_pass(); }, beaten_by);
    if (!c.hooks.battles_alone) {
        refresh_owner_marks(c);  // the end of the retreat pass: a colony that joins below is marked by step 29 only
    }
    // What an empire finds at a star it reaches: natives that join, technologies.
    DiscoveryEffects fx;
    fx.join = [&c](int star, int empire) {
        auto joined = NativesJoin::no_planet;
        int colony = -1;
        with_ai(c, [&](Ai& ai) { joined = ai.join_colony(star, empire, &colony); });
        if (joined == NativesJoin::yes) {
            c.ts.joined_colonies.push_back(static_cast<std::uint16_t>(colony));
        }
        OPENMOO2_LOG_DEBUG("sim", "turn {}: the natives at star {} join empire {}: {}", turn_text(c.ts.stardate), star,
                           empire, joined == NativesJoin::yes);
        return joined;
    };
    fx.artifacts = [&c](int star, int empire) {
        // The original updates the empire's ship designs inside every gain (an AI's designing draws numbers there),
        // so the update runs inside every gain, not at the research check of step 31 (#192).
        std::array<int, 2> techs{};
        with_research_designs(c, [empire, &techs](Research& r) { techs = r.artifact_technologies(empire); });
        OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} finds the technologies [{}] at star {}", turn_text(c.ts.stardate),
                           empire, joined(techs), star);
        // quirk: with two technologies of which the second finds nothing left, the original says nothing at all: the
        // places are filled from the back. With fix.ui.artifact_technologies the one there is moves to the front.
        if (c.r.small.fix_artifact_technologies && techs[0] == 0) {
            std::swap(techs[0], techs[1]);
        }
        if (techs[0] != 0) {
            c.message(empire, make_message(MessageKind::artifacts).b(2, star).b(3, techs[0]).b(4, techs[1]));
        }
    };
    star_discoveries(ts, c.r.small, presence, fx);
    // Empires without a colony are out.
    (void)eliminate_beaten(c, false);
}

// Step 22: every colony's growth, ground troops and production. An abandoned colony loses its buildings with all that
// hangs on them and is destroyed at the end; its message goes between those of the other colonies.
void colony_step(Ctx& c) {
    with_ai(c, [&c](Ai& ai) {
        TurnState& ts = c.ts;
        EconomyState& st = ai.state();
        const AiFleetEnv env = fleet_env(c);
        ts.movement_shell.restrict_mode = ts.diplomacy.flux_state;
        AiFleets fl(ai, ts.movement_shell, c.r.movement, c.r.leaders, ts.ai_fleet_data, env);
        ColonyLoss* loss_ptr = nullptr;
        const ColonyAttackRules rules = colony_rules(c);
        ColonyAttackEnv cae = colony_env(c, ai, fl, st, loss_ptr);
        cae.message = [&st](int planet, int cause, int leader, int outpost, int owner) {
            st.messages.emplace_back(
                owner, make_message(MessageKind::colony_lost).w(2, planet).w(4, cause).w(6, leader).b(8, outpost));
        };
        ColonyLoss loss(st, rules, cae);
        loss_ptr = &loss;
        Economy& e = ai.economy();
        set_up_economy(c, st, e);
        e.set_abandoned_colony([&loss](int colony, int building) { loss.remove_building(colony, building); },
                               [&loss](int colony) { loss.destroy_colony(colony, 3); });
        e.apply_all_colony_changes();
    });
}

void council_colony_routines(Ctx& c, int colony, int owner, bool destroy) {
    TurnState& ts = c.ts;
    OPENMOO2_LOG_DEBUG("sim", "turn {}: colony {} {} (owner {})", turn_text(ts.stardate), colony,
                       destroy ? "is destroyed" : "is set up for its new owner", owner);
    with_ai(c, [&](Ai& ai) {
        EconomyState& st = ai.state();
        const AiFleetEnv env = fleet_env(c);
        ts.movement_shell.restrict_mode = ts.diplomacy.flux_state;
        AiFleets fl(ai, ts.movement_shell, c.r.movement, c.r.leaders, ts.ai_fleet_data, env);
        ColonyLoss* loss_ptr = nullptr;
        const ColonyAttackRules rules = colony_rules(c);
        const ColonyAttackEnv cae = colony_env(c, ai, fl, st, loss_ptr);
        ColonyLoss loss(st, rules, cae);
        loss_ptr = &loss;
        if (destroy) {
            loss.destroy_colony(colony, -1);
            return;
        }
        // The rest of 0xE481F after the star marks: the fleet travel times (when the colony was transferring), the
        // colony's environment, the pops above the race limits, the queue, the colony step and food shipping and the
        // new owner's empire sums.
        if (st.colonies.u8(colony, 0x163) != 0) {
            cae.recompute_etas(-1, true);
        }
        ai.economy().environment(colony);
        loss.population_limits(colony);
        loss.clear_queue(colony);
        // 0xE1E84: only for a colony whose byte +6 is clear.
        if (st.colonies.u8(colony, 6) == 0) {
            ai.colony_step_and_shipping(colony);
        }
        ai.economy().player_stats(owner);
        colony_to_empire_tail(st.colonies, st.planets, st.stars, colony, owner);
    });
}

}  // namespace

// ---- the public entry points ----

const std::array<StepInfo, kTurnStepCount>& turn_steps() {
    return kSteps;
}

// Reads the tables area by area; the first error ends it.
Expected<TurnRules, std::string> TurnRules::from_rule_file(const RuleFile& file) {
    auto economy = EconomyRules::from_rule_file(file);
    if (!economy) {
        return Unexpected{economy.error()};
    }
    auto research = ResearchRules::from_rule_file(file);
    if (!research) {
        return Unexpected{research.error()};
    }
    auto diplomacy = DiplomacyRules::from_rule_file(file);
    if (!diplomacy) {
        return Unexpected{diplomacy.error()};
    }
    auto espionage = EspionageRules::from_rule_file(file);
    if (!espionage) {
        return Unexpected{espionage.error()};
    }
    auto leaders = LeaderRules::from_rule_file(file);
    if (!leaders) {
        return Unexpected{leaders.error()};
    }
    auto events = EventRules::from_rule_file(file);
    if (!events) {
        return Unexpected{events.error()};
    }
    auto council = CouncilRules::from_rule_file(file);
    if (!council) {
        return Unexpected{council.error()};
    }
    auto movement = MovementRules::from_rule_file(file);
    if (!movement) {
        return Unexpected{movement.error()};
    }
    auto ai = AiRules::from_rule_file(file);
    if (!ai) {
        return Unexpected{ai.error()};
    }
    auto design = DesignRules::from_rule_file(file);
    if (!design) {
        return Unexpected{design.error()};
    }
    auto combat = CombatRules::from_rule_file(file);
    if (!combat) {
        return Unexpected{combat.error()};
    }
    auto small = TurnSmallRules::from_rule_file(file);
    if (!small) {
        return Unexpected{small.error()};
    }
    auto endgame = EndgameRules::from_rule_file(file);
    if (!endgame) {
        return Unexpected{endgame.error()};
    }
    auto tactical = TacticalRules::from_rule_file(file);
    if (!tactical) {
        return Unexpected{tactical.error()};
    }
    auto tactical_setup = TacticalSetupRules::from_rule_file(file);
    if (!tactical_setup) {
        return Unexpected{tactical_setup.error()};
    }
    auto picks_again = PicksAgainRules::from_rule_file(file);
    if (!picks_again) {
        return Unexpected{picks_again.error()};
    }
    return TurnRules{*economy, *research, *diplomacy, *espionage,      *leaders,     *events,
                     *council, *movement, *ai,        *design,         combat->crew, *combat,
                     *small,   *endgame,  *tactical,  *tactical_setup, *picks_again};
}

std::optional<int> run_tactical_battle(TurnState& ts, const TurnRules& rules, const TurnHooks& hooks,
                                       const BattleFight& fight, std::string* why) {
    TurnReport rep;
    Ctx c{ts, rules, hooks, rep};
    c.step = kStepTurnBattleSearch;
    sync_shells(ts);  // run_turn does it before every step
    std::optional<int> result;
    with_ai(c, [&c, &ts, &fight, why, &result](Ai& ai) {
        EconomyState& st = ai.state();
        AiFleetEnv env = fleet_env(c);
        AiFleets fl(ai, ts.movement_shell, c.r.movement, c.r.leaders, ts.ai_fleet_data, env);
        BattleFight f = fight;
        result = tactical_auto(c, ai, fl, st, f, why);
    });
    OPENMOO2_LOG_DEBUG("sim", "turn {}: tactical battle at star {}: {} attacks {}, result {}", turn_text(ts.stardate),
                       fight.star, fight.attacker, fight.defender, result ? std::to_string(*result) : "none");
    return result;
}

TurnReport run_turn(TurnState& ts, const TurnRules& rules, const TurnHooks& hooks) {
    TurnReport rep;
    Ctx c{ts, rules, hooks, rep};
    OPENMOO2_LOG_DEBUG("sim", "turn {} begins: {} empires, {} stars, {} colony slots, {} ship slots, game mode {}",
                       turn_text(ts.stardate), ts.num_players, ts.num_stars, ts.num_colonies, ts.num_ships,
                       ts.game_mode);
    ts.draws.clear();
    ts.rng.set_log(&ts.draws);
    // fix.economy.job_memory: no memory
    ts.economy_shell.job_memory =
        rules.small.fix_job_memory ? JobMemory{} : JobMemory{true, ts.job_memory.sets, ts.job_memory.in_rating};
    ts.economy_shell.completion_pays_back = !rules.small.fix_economy_step_first;  // nothing was booked for it
    // The AI data pass (step 5, not ported) stores per empire the number of empires it is in contact with (empire info
    // +10, labels.csv empire_stat_ptr); the AI spy plan only starts when it is positive. Computed here from the contact
    // table, which is what the pass reads (hypothesis, checked against the recorded spy draws).
    ts.espionage.star_stat.fill(0);
    for (int p = 0; p < std::min(ts.num_players, layout_of(ts.players).slots); ++p) {
        int in_contact = 0;
        for (int o = 0; o < ts.num_players; ++o) {
            if (o != p && ts.players.u8_of(p, dip::kContact, o) != 0 && !eliminated(ts, o)) {
                ++in_contact;
            }
        }
        ts.espionage.star_stat[static_cast<std::size_t>(p)] = in_contact;
    }

    // Call order. fix.turn.economy_step_first moves the player economy step before the colony step (1.40b23).
    std::array<const StepInfo*, kTurnStepCount> order{};
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = &kSteps[i];
    }
    if (rules.small.fix_economy_step_first) {
        const auto first = order.begin() + (kStepTurnColonyStep - 1);
        const auto econ = order.begin() + (kStepTurnPlayerEconomyStep - 1);
        std::rotate(first, econ, econ + 1);
    }
    for (const StepInfo* step : order) {
        const StepInfo& info = *step;
        StepRun run;
        run.step = info.number;
        run.label = info.label;
        run.kind = info.kind;
        c.step = info.number;
        ts.step = info.number;
        // Conditions of the calls (turn-sequence.md section 2).
        bool ran = true;
        if (info.number == kStepInvaderTurn) {
            ran = ts.options.invader_attacks != 0;
        } else if (info.number == kStepCouncilTrigger) {
            ran = ts.game_mode == 0 && ts.council.suppress_end == 0;
        }
        if (!ran) {
            OPENMOO2_LOG_TRACE("sim", "turn {} step {} {}: not called", turn_text(ts.stardate), info.number,
                               info.label);
            rep.runs.push_back(run);
            continue;
        }
        run.ran = true;
        OPENMOO2_LOG_SCOPE("sim::turn step", "turn={} step={} {}", ts.stardate, info.number, info.label);
        OPENMOO2_LOG_TRACE("sim", "turn {} step {} {} begins", turn_text(ts.stardate), info.number, info.label);
        sync_shells(ts);
        ts.step_first_draw = ts.draws.size();
        run.first_draw = ts.draws.size();
        const std::size_t effects_before = ts.effects.size();
        if (hooks.before_step) {
            hooks.before_step(ts, info.number);
        }
        const auto& replace = hooks.replace[static_cast<std::size_t>(info.number)];
        if (replace) {
            run.hooked = true;
            replace(ts);
        } else {
            // What each step is: kSteps.
            switch (info.number) {
                case kStepInvaderTurn:
                    invader_turn(ts, rules.small.invaders,
                                 [&c](int size, int leader, int star) { return place_invader(c, size, leader, star); });
                    break;
                case kStepAiComputeData:
                    give_up_beaten_stars(ts, rules);
                    // the empire ratings of the data pass draw inside AiFleets::data_tables (#192)
                    with_ai(c, [&c](Ai& ai) {
                        ai.data_pass(c.ts.num_stars, c.r.movement.black_hole_radius);
                        ai.strengths() = ai.strength_pass();
                        const AiFleetEnv env = fleet_env(c);
                        AiFleets fl(ai, c.ts.movement_shell, c.r.movement, c.r.leaders, c.ts.ai_fleet_data, env);
                        fl.data_tables();
                    });
                    break;
                case kStepPlayerPicksRestore:
                    changed_picks_step(ts);
                    break;
                case kStepDiplomacyWarMemoryUpdate:
                    with_ai(c, [&c](Ai& ai) {
                        const AiFleetEnv env = fleet_env(c);
                        c.ts.movement_shell.restrict_mode = c.ts.diplomacy.flux_state;
                        AiFleets fl(ai, c.ts.movement_shell, c.r.movement, c.r.leaders, c.ts.ai_fleet_data, env);
                        fl.note_war_targets();
                    });
                    break;
                case kStepLeaderStrandedMarks:
                    break;  // the original's routine reads only (turn-sequence.md section 8)
                case kStepAiFleetPass:
                    with_ai(c, [&c](Ai& ai) { fleet_pass(c, ai); });
                    break;
                case kStepAiEmpireNeeds:
                    with_ai(c, [&c](Ai& ai) {
                        if (c.hooks.ai_ship_strengths) {
                            ai.strengths() = c.hooks.ai_ship_strengths(c.ts);
                        }
                        ai.needs() = ai.compute_empire_needs(ai.strengths());
                    });
                    break;
                case kStepAiColonyPlannerPass:
                    with_ai(c, [](Ai& ai) {
                        ai.planner_pass(true);
                        ai.trade_goods_after_pass();
                    });
                    break;
                case kStepAiColonisePass: {
                    std::vector<int> removed;
                    with_ai(c, [&removed, &c](Ai& ai) { removed = ai.colonise_pass(c.ts.num_stars); });
                    if (!removed.empty()) {
                        with_movement(c, [&removed](Movement& m) {
                            for (const int ship : removed) {
                                m.remove_ship(ship);
                            }
                            return true;
                        });
                        refresh_owner_marks(c);
                    }
                    break;
                }
                case kStepReportsClear:
                    ts.interesting.fill(0);
                    ts.reports_done = 0;
                    ts.colonise_done.fill(0);
                    ts.spy_reports.clear();
                    break;
                case kStepHistoryRecord:
                    record_history(ts, c.r.economy);
                    break;
                case kStepFleetMovementPass:
                    refresh_owner_marks(c);
                    with_movement(c, [](Movement& m) {
                        m.movement_pass();
                        return true;
                    });
                    break;
                case kStepShipsRemoveDead:
                    with_movement(c, [&ts](Movement& m) {
                        for (int slot = ts.num_ships - 1; slot >= 0; --slot) {
                            const int mode = ts.movement_shell.ships.i8(slot, 0x64);
                            if (mode == 7 || mode == 8) {
                                m.remove_ship(slot);
                            }
                        }
                        return true;
                    });
                    break;
                case kStepTurnBattleSearch:
                    battle_step(c);
                    break;
                case kStepLeaderCrewTrainingStep:
                    crew_training(ts, c.r.small, c.r.leaders);
                    break;
                case kStepTreatyValuesStep: {
                    // The leader levels come from the economy port, which borrows the tables: read them first.
                    std::array<int, kLeaderSlotCount> levels{};
                    std::array<bool, kLeaderSlotCount> employed{};
                    for (int l = 0; l < kLeaderSlotCount; ++l) {
                        const int employer = ts.leaders.i8(l, 0x3A);
                        employed[static_cast<std::size_t>(l)] = employer >= 0 && employer < ts.num_players;
                    }
                    with_economy(c, [&levels, &employed](Economy& e) {
                        for (int l = 0; l < kLeaderSlotCount; ++l) {
                            if (employed[static_cast<std::size_t>(l)]) {
                                levels[static_cast<std::size_t>(l)] = e.officer_level(l);
                            }
                        }
                    });
                    treaty_values_step(ts, c.r.small,
                                       [&levels](int leader) { return levels[static_cast<std::size_t>(leader)]; });
                    break;
                }
                case kStepShipSlotsReserve:
                    ship_slots_reserve(ts, c.r.small, ts.current_player);
                    break;
                case kStepStarControllerPass: {
                    star_holders_pass(ts, c.r.small.fix_settlers_together);
                    // Behind the risings, and here because this step says who may settle where. What the beaten held
                    // goes to the others, so the bases without a place go after the look (#2214).
                    bool fell = false;
                    if (rules.small.beaten_at_once && !hooks.battles_alone) {
                        // Whoever has nowhere to settle goes first: the star of a colony ship may be free then (#2219).
                        for (const int later : {empires_with_settlers(ts), 0}) {
                            if (eliminate_beaten(c, true, later) > 0) {
                                fell = true;
                                star_holders_pass(ts, c.r.small.fix_settlers_together);
                            }
                        }
                    }
                    scrap_bases(ts, c.r.economy.base_refund(), c.r.economy.repeat_settlement_base);
                    if (fell) {  // the steps 32, 34 and 35 still counted with them (#2213)
                        lift_blockades_of_beaten(ts);
                        with_economy(c, [&ts](Economy& e) {
                            e.all_colony_calculations();
                            for (int p = 0; p < ts.num_players; ++p) {
                                e.player_stats(p);  // a tribute goes by the new income of the one who pays
                            }
                        });
                        ship_slots_reserve(ts, c.r.small, ts.current_player);
                    }
                    break;
                }
                case kStepSupplyRecallPass:
                    withdraw(c, [](Movement& m) { return m.recall_pass(); });
                    refresh_owner_marks(c);
                    break;
                case kStepDiplomacyPendingActions:
                    with_diplomacy(c, [](Diplomacy& d) { d.pending_actions(); });
                    break;
                case kStepDiplomacyTurnBegin:
                    with_diplomacy(c, [](Diplomacy& d) { d.turn_begin(); });
                    break;
                case kStepDiplomacyAiPlannerPass:
                    with_diplomacy(c, [](Diplomacy& d) { d.ai_planners(); });
                    break;
                case kStepDiplomacyAttitudeDrift:
                    with_diplomacy(c, [](Diplomacy& d) { d.attitude_drift(); });
                    break;
                case kStepAiLeaderTurn: {
                    // Offers and rescues, then per computer empire (highest first) the assignment of its idle leaders
                    // on the AI data pass's tables of step 5 (#211).
                    LeaderAssignTables t;
                    t.colonies = &ts.colonies;
                    t.planets = &ts.planets;
                    t.num_colonies = ts.num_colonies;
                    t.num_ships = ts.num_ships;
                    t.colony_info = ts.ai_data.colony;
                    t.star_counts = ts.ai_data.star;
                    with_leaders(c, [&ts, &t](Leaders& l) {
                        l.ai_offers();
                        for (int p = ts.num_players - 1; p >= 0; --p) {
                            if (ts.leader_state.players.u8(p, kCtl) != kHumanCtl) {
                                l.ai_assign(p, t);
                            }
                        }
                    });
                    break;
                }
                case kStepAiResearchPass:
                    ai_research_pass(c);
                    break;
                case kStepSpyTurn:
                    with_espionage(c, [&c](Espionage& e) {
                        if (!e.turn()) {
                            c.fail("espionage", "a government outside the defence table");
                        }
                    });
                    break;
                case kStepTurnColonyStep: {
                    const std::size_t first = ts.effects.size();
                    colony_step(c);
                    // fix.turn.economy_step_first: step 31 ran before the ships were built, so their flags are cleared
                    // here, or a new ship of a computer empire would be free for one turn more (#1764).
                    if (rules.small.fix_economy_step_first) {
                        clear_new_ai_ships(ts);
                    }
                    // A completed building id 45 makes the original recount the travel turns of every other empire's
                    // fleets in flight (0x10041C, inside the building routine; no colony step reads them).
                    for (std::size_t i = first; i < ts.effects.size(); ++i) {
                        const TurnEffect& e = ts.effects[i];
                        if (e.source == "economy" && e.v.size() == 3 &&
                            e.v[0] == static_cast<std::int64_t>(EffectKind::fleet_etas)) {
                            const int skip = static_cast<int>(e.v[2]);
                            if (!with_movement(c, [skip](Movement& m) { return m.recompute_etas(skip); })) {
                                c.fail("movement", "a fleet travel time the original would not finish");
                            }
                        }
                    }
                    break;
                }
                case kStepAbsorbPass:
                    absorb_pass(c);
                    break;
                case kStepDetermineEvent:
                    event_step(c, true);
                    break;
                case kStepEventTurnEffects:
                    event_step(c, false);
                    break;
                case kStepEconColonyPass:
                case kStepEconColonyPassSecond:
                    with_economy(c, [](Economy& e) { e.all_colony_calculations(); });
                    if (info.number == kStepEconColonyPass && rules.small.fix_economy_step_first) {
                        close_early_booking(c);
                    }
                    break;
                case kStepTurnPlayerEconomyStep:
                    player_economy_step(c);
                    break;
                case kStepStarBlockadePass:
                    star_blockade_pass(ts, [&c](int amount, int blocker, int blocked, int star) {
                        with_diplomacy(c, [=](Diplomacy& d) { d.relation_event(amount, blocker, blocked, 7, star); });
                    });
                    break;
                case kStepPopTransportsStep:
                    pop_transports_step(
                        ts,
                        [&c](int colony, int race) {
                            int limit = 0;
                            with_economy(c, [&](Economy& e) { limit = e.colony_race_max_pop(colony, race); });
                            return limit;
                        },
                        [&c](int empire, int planet, int arrived, int killed, bool blockade, SettlersLost lost) {
                            c.message(empire, settlers_message(planet, arrived, killed, blockade,
                                                               c.r.small.fix_settlers_lost ? lost : SettlersLost::no));
                        });
                    break;
                case kStepColonyGroundPass:
                    with_fleets(c, [&ts](AiFleets&, ColonyLoss& loss) {
                        const RecordTable& col = ts.economy_shell.colonies;
                        for (int k = 0; k < ts.num_colonies; ++k) {
                            if (col.i8(k, 0) != -1 && col.u8(k, 6) == 0) {
                                loss.rising(k);
                            }
                        }
                    });
                    with_events(c, [](Events& e) { e.follow_owners(); });  // the news of this turn come later (#2125)
                    break;
                case kStepShipsDriveUpgrade: {
                    PerEmpire<int> drive{};
                    with_movement(c, [&drive, slots = layout_of(ts.players).slots](Movement& m) {
                        for (int p = 0; p < slots; ++p) {
                            drive[static_cast<std::size_t>(p)] = m.best_drive(p);
                        }
                        return true;
                    });
                    constexpr int kFullHullSpeed = 13;  // column of hull class 0 in design.drive
                    ships_refresh(ts, drive, [&c](int type, int hull) {
                        if (type >= kDesignDrives || hull > 5) {
                            return 0;
                        }
                        return static_cast<int>(c.r.design.drive[static_cast<std::size_t>(type)]
                                                                [static_cast<std::size_t>(kFullHullSpeed + hull)]);
                    });
                    break;
                }
                case kStepStarHoldMaskUpdate:
                    star_hold_marks(ts);
                    break;
                case kStepLeaderExperiencePass:
                    with_leaders(c, [](Leaders& l) { l.experience_pass(); });
                    break;
                case kStepLeaderTimers:
                    with_leaders(c, [](Leaders& l) { l.timers(); });
                    break;
                case kStepContactRecalc:
                    contact_recalc(c);
                    break;
                case kStepDiplomacyFirstContact:
                    with_diplomacy(c, [](Diplomacy& d) { d.first_contact(); });
                    break;
                case kStepDiplomacyAiMessages:
                    with_diplomacy(c, [](Diplomacy& d) { d.ai_messages(); });
                    break;
                case kStepDiplomacyTurnEnd:
                    with_diplomacy(c, [&ts](Diplomacy& d) { d.turn_start(ts.people_equal ? -1 : ts.current_player); });
                    break;
                case kStepCouncilTrigger:
                    council_trigger(c);
                    break;
                case kStepLeaderOfferRoll:
                    with_leaders(c, [&ts](Leaders& l) {
                        for (int p = 0; p < ts.num_players; ++p) {
                            l.offer_roll(p);
                        }
                    });
                    break;
                case kStepEventMessages:
                    event_messages(c);
                    break;
                default:
                    break;  // UI steps and explicit hook points without a hook: nothing to do
            }
        }
        tidy_ship_marks(ts);  // of a campaign; nothing without one
        run.draws = ts.draws.size() - run.first_draw;
        run.effects = ts.effects.size() - effects_before;
        rep.runs.push_back(run);
        OPENMOO2_LOG_DEBUG("sim", "turn {} step {} {}: draws={} effects={} hooked={}", turn_text(ts.stardate),
                           info.number, info.label, run.draws, run.effects, run.hooked);
        if (run.draws > 0) {
            OPENMOO2_LOG_TRACE("sim", "turn {} step {}: rnd of {}", turn_text(ts.stardate), info.number,
                               draw_ranges(ts.draws, run.first_draw));
        }
        if (hooks.after_step) {
            hooks.after_step(ts, run);
        }
        if (!rep.ok) {
            break;
        }
    }
    ts.rng.set_log(nullptr);
    ts.economy_shell.completion_pays_back = true;
    OPENMOO2_LOG_DEBUG("sim", "turn {} ends: ok={} draws={} effects={} notes={} colony slots={} ship slots={}",
                       turn_text(ts.stardate), rep.ok, ts.draws.size(), ts.effects.size(), ts.notes.size(),
                       ts.num_colonies, ts.num_ships);
    // fix.leaders.navigator_at_once: since the ships moved a pilot can have come on board, fallen or left, and the map
    // shows the turns they need from now on (#1434).
    if (rep.ok && rules.leaders.fix_navigator_at_once) {
        with_movement(c, [](Movement& m) {
            m.follow_pilots();
            return true;
        });
    }
    // The new date, the map's owner marks and what the human empires have to look at.
    if (rep.ok) {
        ++ts.stardate;
        if (!c.hooks.battles_alone) {
            for (int s = 0; s < ts.num_stars; ++s) {
                rep.marks_before_reports.push_back(static_cast<std::uint8_t>(ts.stars.u8(s, kStarMarkOwner)));
            }
            // The original does this when the free map comes back (0x86188, 0x8A84B): step 41 may have changed whom the
            // viewer has met.
            refresh_owner_marks(c);
        }
        rep.players_before_reports = ts.players;
        rep.ships_before_reports = ts.ships;
        if (ts.game_mode != kHotseatMode) {
            finish_turn_reports(ts, rules);
        }
        sync_shells(ts);
    }
    ts.job_memory = std::exchange(ts.economy_shell.job_memory, JobMemory{});
    return rep;
}

void refresh_owner_marks(TurnState& ts, const TurnRules& rules) {
    const TurnHooks hooks;
    TurnReport report;
    Ctx c{ts, rules, hooks, report};
    refresh_owner_marks(c);
}

void take_seat(TurnState& ts, const TurnRules& rules, PlayerId player) {
    OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} sits down after empire {}", turn_text(ts.stardate),
                       static_cast<int>(player), ts.current_player);
    ts.current_player = static_cast<int>(player);
    ts.council.current = ts.current_player;
    const TurnHooks hooks;
    TurnReport report;
    Ctx c{ts, rules, hooks, report};
    refresh_owner_marks(c);
    finish_turn_reports(ts, rules);
    sync_shells(ts);
}

// Whether the reports of `player` can be probed now.
static bool reports_turn(const TurnState& ts, int player) {
    return ts.players.u8(player, kCtl) == kHumanCtl && (ts.game_mode != kHotseatMode || player == ts.current_player);
}

void update_reports_done(TurnState& ts, bool settlers_together) {
    if (ts.stardate == 35000) {
        return;  // the probe does nothing at the start of the game
    }
    for (int p = 0; p < std::min(ts.num_players, layout_of(ts.players).slots); ++p) {
        const auto bit = static_cast<EmpireMask>(1U << p);
        if ((ts.reports_done & bit) != 0 || !reports_turn(ts, p)) {
            continue;
        }
        // An empire without a target field has to choose one (0xFD911: only while field 0 counts as known).
        const bool no_field = ts.players.u8(p, 0x321) == 0 && ts.players.u8(p, 0xC4) == 3;
        const bool pending = no_field || ts.players.u8(p, 0x30) != 0 || ts.players.u8(p, 0x5A1) != 0xFF ||
                             (ts.players.u8(p, 0x155) == 3 && ts.players.u8(p, 0x8DD) == 0) ||
                             turn_window_waits(ts, static_cast<PlayerId>(p)) ||
                             mark_settled_stars(ts, p, settlers_together);
        OPENMOO2_LOG_TRACE("sim", "turn {}: empire {} has something to look at: {}", turn_text(ts.stardate), p,
                           pending);
        if (!pending) {
            ts.reports_done = static_cast<EmpireMask>(ts.reports_done | bit);
        }
    }
}

void finish_turn_reports(TurnState& ts, const TurnRules& rules) {
    settle_requests(ts, rules);
    update_reports_done(ts, rules.small.fix_settlers_together);
    if (ts.stardate == 35000) {
        return;
    }
    for (int p = 0; p < std::min(ts.num_players, layout_of(ts.players).slots); ++p) {
        // The audiences come first too: a tribute agreed there counts in the calculation (#235).
        if (reports_turn(ts, p) && !mark_settled_stars(ts, p, rules.small.fix_settlers_together) &&
            !next_empire_message(ts, static_cast<PlayerId>(p)).has_value()) {
            OPENMOO2_LOG_TRACE("sim", "turn {}: the new ships of empire {} leave", turn_text(ts.stardate), p);
            (void)send_new_ships(ts, rules, static_cast<PlayerId>(p));
        }
    }
}

namespace {
// The summary masks of one star from its colonies.
void star_marks(TurnState& ts, int star) {
    recalc_star_marks(ts.stars, ts.planets, ts.colonies, ts.players, star);
}
}  // namespace

// ---- single routines for the player's orders and the tests, on a state outside a turn ----

// The leader shell for the player's orders (leader_orders.cpp, #247). Returns the error text.
std::string run_leader_routine(TurnState& ts, const TurnRules& rules, const std::function<void(Leaders&)>& fn) {
    sync_shells(ts);
    TurnReport report;
    const TurnHooks hooks;
    Ctx c{ts, rules, hooks, report};
    c.step = 1;
    with_leaders(c, [&fn](Leaders& l) { fn(l); });
    OPENMOO2_LOG_TRACE("sim", "turn {}: leader order run, ok={}", turn_text(ts.stardate), report.ok);
    return report.ok ? std::string{} : report.error;
}

// The colonies of `player` at `star`, or all of that empire with its sums, are calculated again after an order.
void recalculate_star(TurnState& ts, const TurnRules& rules, int star, int player) {
    OPENMOO2_LOG_TRACE("sim", "turn {}: star {} calculated again for empire {}", turn_text(ts.stardate), star, player);
    sync_shells(ts);
    TurnReport report;
    const TurnHooks hooks;
    Ctx c{ts, rules, hooks, report};
    c.step = 1;
    with_ai(c, [star, player](Ai& ai) { ai.star_calculation(star, player); });
}

void recalculate_empire(TurnState& ts, const TurnRules& rules, int player) {
    OPENMOO2_LOG_TRACE("sim", "turn {}: empire {} calculated again", turn_text(ts.stardate), player);
    sync_shells(ts);
    TurnReport report;
    const TurnHooks hooks;
    Ctx c{ts, rules, hooks, report};
    c.step = 1;
    with_ai(c, [player](Ai& ai) { ai.player_calculations(player); });
}

// ---- for the orders of a campaign (turn_campaign.hpp) ----

namespace {
// Runs `fn` like a step of a turn, without a trace in the reports and the random stream.
template <class Fn>
std::string run_quietly(TurnState& ts, const TurnRules& rules, Fn fn) {
    sync_shells(ts);
    TurnReport report;
    const TurnHooks hooks;
    Ctx c{ts, rules, hooks, report};
    c.step = 1;
    const std::size_t effects = ts.effects.size(), notes = ts.notes.size();
    const Rng before = ts.rng;
    const auto interesting = ts.interesting;
    fn(c);
    ts.effects.resize(effects);
    ts.notes.resize(notes);
    ts.rng = before;
    ts.interesting = interesting;
    return report.ok ? std::string{} : report.error;
}
}  // namespace

std::string run_ai_routine(TurnState& ts, const TurnRules& rules, const std::function<void(Ai&)>& fn) {
    return run_quietly(ts, rules, [&fn](Ctx& c) { with_ai(c, fn); });
}

std::array<std::uint8_t, 0x63> raid_design(TurnState& ts, const TurnRules& rules, bool invaders, int which,
                                           std::array<int, 2>& crew) {
    std::array<std::uint8_t, 0x63> out{};
    crew = {};
    (void)run_quietly(ts, rules, [&](Ctx& c) {
        if (invaders) {
            const int level = rules.small.invaders.crew_level;
            crew = {level, rules.small.crew_level_start[static_cast<std::size_t>(level)] + 1};
            out = invader_design(layout_of(ts.players), which, ts.difficulty,
                                 ts.invader_names.at(static_cast<std::size_t>(which)), &rules.design,
                                 rules.small.fix_invader_bomb_arc);
            return;
        }
        with_fleets(c, [&](AiFleets& fleets, ColonyLoss&) { out = fleets.monster_design(which); });
    });
    return out;
}

std::string run_movement_routine(TurnState& ts, const TurnRules& rules, const std::function<void(Movement&)>& fn) {
    return run_quietly(ts, rules, [&fn](Ctx& c) {
        with_movement(c, [&fn](Movement& m) {
            fn(m);
            return true;
        });
    });
}

std::string run_diplomacy_routine(TurnState& ts, const TurnRules& rules, const std::function<void(Diplomacy&)>& fn) {
    return run_quietly(ts, rules, [&fn](Ctx& c) { with_diplomacy(c, fn); });
}

std::string run_technology_gain(TurnState& ts, const TurnRules& rules, int empire, int technology) {
    return run_quietly(ts, rules, [=](Ctx& c) { gain_technology(c, empire, technology); });
}

std::string run_field_brought(TurnState& ts, const TurnRules& rules, int empire, int field, int levels, bool behind) {
    return run_quietly(ts, rules, [=](Ctx& c) {
        with_research_designs(c, [&](Research& r) {
            if (!r.bring_field(empire, field, levels, behind)) {
                c.fail("research", "a field that comes along and that the original would not leave");
            }
        });
    });
}

std::string run_technology_lock(TurnState& ts, const TurnRules& rules, int empire, int technology, bool locked) {
    return run_quietly(ts, rules, [=](Ctx& c) {
        with_research_designs(c, [&](Research& r) {
            if (!r.lock_app(empire, technology, locked)) {
                c.fail("research", "a lock of the research that the original would not leave");
            }
        });
    });
}

std::string run_technology_loss(TurnState& ts, const TurnRules& rules, int empire, int technology) {
    return run_quietly(ts, rules, [=](Ctx& c) {
        with_research_designs(c, [&](Research& r) {
            if (!r.take_app(empire, technology)) {
                c.fail("research", "a technology that is taken and that the original would not leave");
            }
        });
    });
}

std::string run_captured_technology(TurnState& ts, const TurnRules& rules, int empire, int technology) {
    return run_quietly(ts, rules, [=](Ctx& c) {
        with_ai_fleets(c, [&c, empire, technology](Ai& ai, AiFleets&, ColonyLoss& loss) {
            battle_gain_tech(c, ai, loss, empire, technology);
        });
    });
}

std::string run_design_prices(TurnState& ts, const TurnRules& rules) {
    return run_quietly(ts, rules, [](Ctx& c) {
        constexpr int kControl = 0x28, kHuman = 100;
        for (int p = 0; p < c.ts.num_players; ++p) {
            if (!eliminated(c.ts, p) && c.ts.players.u8(p, kControl) == kHuman) {
                with_ship_design(c, p, [p](ShipDesign& sd) { sd.reprice_designs(p); });
            }
        }
    });
}

void apply_council_bodies(TurnState& ts, const TurnRules& rules, const std::vector<CouncilEffect>& effects) {
    sync_shells(ts);
    TurnReport report;
    const TurnHooks hooks;
    Ctx c{ts, rules, hooks, report};
    c.step = 1;
    apply_end_bodies(c, effects);
}

void person_leaves(TurnState& ts, const TurnRules& rules, int empire, const LeaveGame& order) {
    sync_shells(ts);
    TurnReport report;
    const TurnHooks hooks;
    Ctx c{ts, rules, hooks, report};
    c.step = 1;
    ts.rng.set_log(&ts.draws);
    if (order.to_computer) {
        constexpr int kPersonality = 0x27, kTurnDone = 0x2D, kClassMix = 0x205, kTheme = 0x206;
        ts.players.w8(empire, kPersonality, order.personality);
        ts.players.w8(empire, kCtl, order.objective);
        ts.players.w8(empire, kClassMix, order.class_mix);
        ts.players.w8(empire, kTheme, order.theme);
        ts.players.w8(empire, kTurnDone, 0);
        design_update(c, empire);  // from now on it builds what a computer player designs
        OPENMOO2_LOG_INFO("sim", "turn {}: a computer player goes on with empire {} (personality {}, objective {})",
                          turn_text(ts.stardate), empire, order.personality, order.objective);
    } else {
        constexpr int kLastAttacker = 0x204, kNobody = 0xFF, kNewsSlot = 29;
        ts.players.w8(empire, kLastAttacker, kNobody);  // nobody has beaten it
        // The original's end of an empire takes only its outposts away: whoever is beaten has no colony left.
        for (int colony = ts.num_colonies - 1; colony >= 0; --colony) {
            constexpr int kOwner = 0, kOutpost = 6;
            if (ts.colonies.i8(colony, kOwner) == empire && ts.colonies.u8(colony, kOutpost) == 0) {
                council_colony_routines(c, colony, -1, true);
            }
        }
        with_endgame(c, [empire](Endgame& body) { body.empire_eliminate(empire); });
        ts.events.w8(kNewsSlot, 0, empire);
        ts.events.w8(kNewsSlot, 1, ev_new);
        OPENMOO2_LOG_INFO("sim", "turn {}: empire {} leaves the game with its person", turn_text(ts.stardate), empire);
    }
    ts.rng.set_log(nullptr);
}

void apply_colony_hand_over(TurnState& ts, const TurnRules& rules, int colony, int owner) {
    sync_shells(ts);
    TurnReport report;
    const TurnHooks hooks;
    Ctx c{ts, rules, hooks, report};
    c.step = 1;
    ts.rng.set_log(&ts.draws);
    colony_to_empire(ts, colony, owner);
    council_colony_routines(c, colony, owner, false);
    ts.rng.set_log(nullptr);
}

void apply_colony_destruction(TurnState& ts, const TurnRules& rules, int colony) {
    sync_shells(ts);
    TurnReport report;
    const TurnHooks hooks;
    Ctx c{ts, rules, hooks, report};
    c.step = 1;
    ts.rng.set_log(&ts.draws);
    council_colony_routines(c, colony, -1, true);
    ts.rng.set_log(nullptr);
}

void update_flux_state(TurnState& ts) {
    constexpr int kFluxSlot = 9, kEventState = 1;
    ts.diplomacy.flux_state = ts.events.u8(kFluxSlot, kEventState);
}

// The part of the technology gain routine that is not a change of the player record (0xE4204): the design lists and the
// empires' drive and range bytes (0x57112, 0x10038C), the star marks of an empire that gained a technology that shows
// on every system (0xE5296 per star) and the recalculation of the empire's colonies and sums (0xE2D72). The effects
// come from `Research::gain_app` in the order the original runs them.
void apply_tech_gain_effects(TurnState& ts, const TurnRules& rules, const std::vector<ResearchEffect>& effects) {
    sync_shells(ts);
    TurnReport report;
    const TurnHooks hooks;
    Ctx c{ts, rules, hooks, report};
    c.step = 1;
    const std::size_t effects_before = ts.effects.size();
    const std::size_t notes_before = ts.notes.size();
    for (const ResearchEffect& e : effects) {
        OPENMOO2_LOG_TRACE("sim", "turn {}: effect {} of a technology gain of empire {} (value {})",
                           turn_text(ts.stardate), static_cast<int>(e.kind), e.player, e.value);
        switch (e.kind) {
            case ResearchEffectKind::recalc_design_lists:
                design_update(c, e.player);
                with_movement(c, [](Movement& m) {
                    m.update_empires();
                    return true;
                });
                break;
            case ResearchEffectKind::all_colonies_update:
                for (int s = ts.num_stars - 1; s >= 0; --s) {
                    star_marks(ts, s);
                }
                break;
            case ResearchEffectKind::recalc_colonies:
                with_economy(c, [&e](Economy& eco) {
                    std::vector<int> mine;
                    for (const int col : eco.live_colonies()) {
                        if (eco.owner(col) == e.player) {
                            mine.push_back(col);
                        }
                    }
                    for (const int col : mine) {
                        eco.colony_pass(col);
                    }
                    eco.food_shipping(e.player);
                    for (const int col : mine) {
                        eco.population_growth(col);
                        eco.specialty(col);
                    }
                    eco.player_stats(e.player);
                });
                break;
            case ResearchEffectKind::extra_recalc:
                first_designs(c, e.player);
                break;
            case ResearchEffectKind::reprice_designs:
                reprice_person(c, e.player);
                break;
        }
    }
    // Outside a turn nobody reads the effects and notes of these calls.
    ts.effects.resize(effects_before);
    ts.notes.resize(notes_before);
}

}  // namespace openmoo2::sim
