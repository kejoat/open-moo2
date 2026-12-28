// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Remembered rules (#1027): a preset stays what it is when the program learns new switches, an own choice stays as it
// was and tells what is new, and the lists of older settings files are read as what was chosen then.
#include "openmoo2/sim/remembered_rules.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace openmoo2::sim;

namespace {

using Ids = std::vector<std::string>;
constexpr auto kFix = RuleOptionKind::fix;

// A made-up registry that learns its last three switches later.
constexpr std::array<RuleOptionDef, 6> kLater{{
    {"fix.area.a", kFix, true, true, "A", "A", "a", "a"},
    {"fix.area.b", kFix, true, true, "B", "B", "b", "b"},
    {"fix.area.c", kFix, false, true, "C", "C", "c", "c"},
    {"fix.new.d", kFix, true, true, "D", "D", "d", "d"},
    {"fix.new.e", kFix, false, true, "E", "E", "e", "e"},
    {"opt.new.f", RuleOptionKind::opt, false, true, "F", "F", "f", "f"},
}};
const std::span<const RuleOptionDef> kNow{kLater.data(), 3};
const std::span<const RuleOptionDef> kThen{kLater};

// "Recommended" as the program of batch 135 wrote it into the settings file.
const Ids kList135{"fix.ai.colony_worth_flags",
                   "fix.colony.repeat_cancel_after_purchase",
                   "fix.combat.damage_quirks",
                   "fix.combat.explosion_draws",
                   "fix.combat.immobile_ship_end",
                   "fix.combat.out_of_range_reads",
                   "fix.combat.screen_independent_rules",
                   "fix.design.miniaturization_loop",
                   "fix.design.tech_of_player_zero",
                   "fix.economy.job_memory",
                   "fix.fleets.chain_bounds",
                   "fix.fleets.consumed_ship_revive",
                   "fix.galaxy.generator_quirks",
                   "fix.galaxy.home_planet_minimum",
                   "fix.galaxy.nebula_kind_repeat",
                   "fix.invaders.tables_in_save",
                   "fix.newgame.advanced_start_lists",
                   "fix.popup.colony_numbers",
                   "fix.popup.colony_ship_count",
                   "fix.popup.freighter_box",
                   "fix.research.ai_pick_nothing_finishable",
                   "fix.research.ai_quirks",
                   "fix.research.chain_self_loop",
                   "fix.specials.claimed_system_keeps_planets",
                   "fix.turn.economy_step_first",
                   "fix.ui.battle_report_names",
                   "fix.ui.list_put_back",
                   "fix.ui.load_list_month",
                   "fix.ui.load_slot_number",
                   "fix.ui.modem_info_button_disabled",
                   "fix.ui.no_false_vesa_message",
                   "fix.ui.no_last_race_button_multiplayer",
                   "fix.ui.no_transport_text",
                   "fix.ui.panel_after_order",
                   "fix.ui.panel_place",
                   "fix.ui.queue_moves",
                   "fix.ui.race_selection_custom_button",
                   "fix.ui.redraw_bounds_checks",
                   "fix.ui.score_icons",
                   "opt.combat.special_destroys_with_initiative"};

// What batches 136 and 137 added to it: the last list written before the repair has these too.
const Ids kSince135{"fix.colony.base_needs_place",
                    "fix.colony.bought_item_locked",
                    "fix.colony.settler_job_check",
                    "fix.colony.spy_without_room",
                    "fix.combat.battle_signs",
                    "fix.combat.black_hole_retreat",
                    "fix.combat.broken_weapon_fires",
                    "fix.combat.capture_crew",
                    "fix.combat.captured_retreat",
                    "fix.combat.jump_breaks_beam",
                    "fix.combat.jump_reach",
                    "fix.combat.planet_range",
                    "fix.combat.raid_last_system",
                    "fix.combat.ship_without_shots",
                    "fix.combat.sphere_reach",
                    "fix.combat.system_exact_damage",
                    "fix.combat.turn_missile_warning",
                    "fix.design.refit_condition",
                    "fix.diplomacy.surrender_technologies",
                    "fix.economy.food_from_production",
                    "fix.economy.scrap_count",
                    "fix.fleets.settlers_together",
                    "fix.galaxy.lone_wormhole",
                    "fix.galaxy.nebula_mark",
                    "fix.galaxy.neighbour_promise",
                    "fix.invaders.bomb_arc",
                    "fix.research.first_turn_points",
                    "fix.research.repair_tech_offer",
                    "fix.ui.lone_repeat",
                    "fix.ui.points_after_landing",
                    "fix.ui.repeat_cost_shown",
                    "fix.ui.research_turns",
                    "opt.ui.refit_price_shown"};

// The list without the ids that `leave_out` names.
Ids without(Ids ids, const Ids& leave_out) {
    std::erase_if(ids, [&](const std::string& id) { return std::ranges::find(leave_out, id) != leave_out.end(); });
    return ids;
}

bool holds(const Ids& ids, std::string_view id) {
    return std::ranges::find(ids, id) != ids.end();
}

}  // namespace

TEST_CASE("remembered rules: a preset takes in the switches that come later (#1027)", "[sim][rules]") {
    for (const RuleMode mode : {RuleMode::classic, RuleMode::remake}) {
        for (const RulePreset preset : {RulePreset::none, RulePreset::all, RulePreset::recommended}) {
            if (preset == RulePreset::all && mode == RuleMode::remake) {
                continue;  // the Remake has no such preset
            }
            INFO(to_string(preset) << ", classic " << (mode == RuleMode::classic));
            const Ids kept = remembered_form(kNow, mode, preset_options(kNow, mode, preset));
            CHECK(kept == Ids{std::string{to_string(preset)}});
            const RememberedRules again = read_remembered(kThen, mode, kept);
            CHECK(again.enabled == preset_options(kThen, mode, preset));
            CHECK(again.newer.empty());
            CHECK(again.dropped == 0);
        }
    }
    // An empty line is "None" too, and a word that the mode does not have switches nothing on.
    CHECK(read_remembered(kThen, RuleMode::remake, {}) == RememberedRules{});
    CHECK(read_remembered(kThen, RuleMode::remake, {"all"}).enabled.empty());
    CHECK(read_remembered(kThen, RuleMode::remake, {"all"}).dropped == 1);
}

TEST_CASE("remembered rules: an own choice stays and tells what is new (#1027)", "[sim][rules]") {
    // Classic: b is left out, c is on although it is not recommended.
    const Ids own{"fix.area.a", "fix.area.c"};
    const Ids kept = remembered_form(kNow, RuleMode::classic, own);
    CHECK(kept == Ids{"-fix.area.b", "fix.area.a", "fix.area.c"});
    CHECK(read_remembered(kNow, RuleMode::classic, kept) == RememberedRules{own, {}, 0});
    const RememberedRules later = read_remembered(kThen, RuleMode::classic, kept);
    CHECK(later.enabled == own);
    CHECK(later.newer == Ids{"fix.new.d"});  // neither b, which was left out, nor e, which is not recommended
    // Accepted once more as it is: from then on nothing is new.
    CHECK(read_remembered(kThen, RuleMode::classic, remembered_form(kThen, RuleMode::classic, later.enabled))
              .newer.empty());
    // The Remake recommends every fix.
    CHECK(read_remembered(kThen, RuleMode::remake, remembered_form(kNow, RuleMode::remake, own)).newer ==
          Ids{"fix.new.d", "fix.new.e"});
    // What does not exist any more is counted, a left-out one is no loss.
    CHECK(read_remembered(kNow, RuleMode::classic, {"-fix.gone.x", "fix.area.a", "fix.gone.y"}).dropped == 1);
}

TEST_CASE("remembered rules: the lists of older versions are read as what was chosen (#1027)", "[sim][rules]") {
    const auto registry = rule_option_registry();
    const auto recommended = [&](RuleMode mode) { return preset_options(registry, mode, RulePreset::recommended); };
    // The first version that remembered rules, one in the middle, the last before this repair.
    const Ids first{"fix.design.miniaturization_loop", "fix.popup.colony_ship_count",
                    "fix.research.ai_pick_nothing_finishable", "fix.research.chain_self_loop",
                    "fix.specials.claimed_system_keeps_planets"};
    REQUIRE(kList135.size() == 40);
    CHECK(read_remembered(registry, RuleMode::remake, first).enabled == recommended(RuleMode::remake));
    CHECK(read_remembered(registry, RuleMode::remake, kList135).enabled == recommended(RuleMode::remake));
    CHECK(read_remembered(registry, RuleMode::remake, kList135).newer.empty());
    Ids last = kList135;
    last.insert(last.end(), kSince135.begin(), kSince135.end());
    CHECK(read_remembered(registry, RuleMode::remake, last).enabled == recommended(RuleMode::remake));
    CHECK(remembered_form(registry, RuleMode::remake, read_remembered(registry, RuleMode::remake, kList135).enabled) ==
          Ids{"recommended"});

    // Classic of the same version: "All" had every fix, "Recommended" not those that change how the game plays.
    const Ids all = without(kList135, {"opt.combat.special_destroys_with_initiative"});
    const Ids gentle =
        without(all, {"fix.ai.colony_worth_flags", "fix.combat.damage_quirks", "fix.combat.explosion_draws",
                      "fix.combat.screen_independent_rules", "fix.design.tech_of_player_zero", "fix.economy.job_memory",
                      "fix.galaxy.generator_quirks", "fix.galaxy.home_planet_minimum", "fix.galaxy.nebula_kind_repeat",
                      "fix.invaders.tables_in_save", "fix.newgame.advanced_start_lists", "fix.research.ai_quirks",
                      "fix.turn.economy_step_first"});
    REQUIRE(gentle.size() == 26);
    CHECK(read_remembered(registry, RuleMode::classic, all).enabled ==
          preset_options(registry, RuleMode::classic, RulePreset::all));
    CHECK(read_remembered(registry, RuleMode::classic, gentle).enabled == recommended(RuleMode::classic));
    // No preset there: it stays, and with it is on what the Remake always did before there was a switch (#1030).
    Ids kept = gentle;
    for (const RuleOptionDef& d : registry) {
        if (d.remake_always && !holds(kList135, d.id)) {
            kept.emplace_back(d.id);
        }
    }
    std::ranges::sort(kept);
    CHECK(read_remembered(registry, RuleMode::remake, gentle).enabled == kept);

    // An own choice of that time: it stays, and only what came later is new. In the Remake that is without what it
    // always did before there was a switch: those are on.
    Ids always;
    for (const RuleOptionDef& d : registry) {
        if (d.remake_always && !holds(kList135, d.id)) {
            always.emplace_back(d.id);
        }
    }
    REQUIRE(holds(always, "fix.ui.lone_repeat"));
    const RememberedRules own = read_remembered(registry, RuleMode::remake, without(kList135, {"fix.ui.queue_moves"}));
    CHECK(own.enabled.size() == 39 + always.size());
    CHECK(own.newer.size() == recommended(RuleMode::remake).size() - 40 - always.size());
    CHECK_FALSE(holds(own.enabled, "fix.ui.queue_moves"));
    CHECK_FALSE(holds(own.newer, "fix.ui.queue_moves"));
    CHECK(holds(own.enabled, "fix.ui.lone_repeat"));
    CHECK(holds(own.newer, "fix.combat.sphere_reach"));
    CHECK_FALSE(holds(own.newer, "fix.colony.garrison_limit"));  // held back, so nothing to get
    const RememberedRules classic =
        read_remembered(registry, RuleMode::classic, without(gentle, {"fix.ui.queue_moves"}));
    CHECK(classic.enabled.size() == 25);  // Classic had the original's way: nothing goes on by itself
    CHECK(holds(classic.newer, "fix.ui.lone_repeat"));
    // A list without any fix does not tell when it was written: none of the old ones is called new.
    const RememberedRules galaxy = read_remembered(registry, RuleMode::remake, {"opt.galaxy.wide"});
    CHECK(holds(galaxy.enabled, "opt.galaxy.shape_16_9"));
    CHECK(galaxy.dropped == 0);
    // "Window" is gone and is no error (#1430).
    const RememberedRules window = read_remembered(registry, RuleMode::remake, {"opt.galaxy.fit_window"});
    CHECK(holds(window.enabled, "opt.galaxy.shape_16_9"));
    CHECK(window.dropped == 0);
    CHECK_FALSE(holds(galaxy.newer, "fix.ui.lone_repeat"));
}

TEST_CASE("remembered rules: a running game keeps what the Remake always did (#1030)", "[sim][rules]") {
    constexpr std::array<RuleOptionDef, 3> kAlways{{
        {"fix.area.a", kFix, true, true, "A", "A", "a", "a"},
        {"fix.area.b", kFix, true, true, "B", "B", "b", "b", true},
        {"fix.area.c", kFix, true, true, "C", "C", "c", "c", true},
    }};
    const std::span<const RuleOptionDef> registry{kAlways};
    // A save that says nothing: both are on. One that switched them off says so.
    CHECK(read_saved_options(registry, {}) == Ids{"fix.area.b", "fix.area.c"});
    CHECK(read_saved_options(registry, {"fix.area.a"}) == Ids{"fix.area.a", "fix.area.b", "fix.area.c"});
    // It names every recommended one that is off (#1094).
    CHECK(saved_options(registry, {"fix.area.b"}) == Ids{"fix.area.b", "-fix.area.a", "-fix.area.c"});
    for (const Ids& on : {Ids{}, Ids{"fix.area.a"}, Ids{"fix.area.b"}, Ids{"fix.area.a", "fix.area.b", "fix.area.c"}}) {
        CHECK(read_saved_options(registry, saved_options(registry, on)) == on);
    }
    // c came after the save: only b is off on purpose.
    CHECK(read_saved_options(registry, {"-fix.area.b"}) == Ids{"fix.area.c"});

    // A game of 2026-12-24 that has another repair of the same day left this one out on purpose.
    const auto real = rule_option_registry();
    CHECK_FALSE(holds(read_saved_options(real, {"fix.colony.spy_without_room"}), "fix.colony.bought_item_locked"));
    CHECK(holds(read_saved_options(real, {"fix.combat.sphere_reach"}), "fix.colony.bought_item_locked"));
    // What such a game gets are repairs of the Remake's "Recommended", and nothing else.
    const Ids recommended = preset_options(real, RuleMode::remake, RulePreset::recommended);
    const Ids old = read_saved_options(real, {});
    CHECK(old.size() == 21);
    for (const std::string& id : old) {
        INFO(id);
        CHECK(holds(recommended, id));
    }
}

TEST_CASE("remembered rules: a running game of the Remake keeps its way with fighters (#1032)", "[sim][rules]") {
    // The Remake had the fault itself, so a game begun before the switch goes on without it; a new one says that it has
    // it.
    constexpr std::string_view kId = "fix.ai.fighter_space";
    const auto registry = rule_option_registry();
    const Ids today = preset_options(registry, RuleMode::remake, RulePreset::recommended);
    REQUIRE(holds(today, kId));
    const Ids before = without(today, {std::string{kId}});
    CHECK_FALSE(holds(read_saved_options(registry, before), kId));
    CHECK_FALSE(holds(read_saved_options(registry, {}), kId));
    CHECK(read_saved_options(registry, saved_options(registry, today)) == today);
}

TEST_CASE("remembered rules: a repair for Classic only is read without a word in the Remake (#1150, #1233)",
          "[sim][rules]") {
    const std::string zoom = "fix.events.arrival_without_zoom";
    const auto registry = rule_option_registry();
    CHECK(classic_only(zoom));
    CHECK_FALSE(classic_only("fix.events.flux_test"));
    REQUIRE(find_rule_option(registry, zoom) != nullptr);
    for (const RuleMode mode : {RuleMode::classic, RuleMode::remake}) {
        const bool classic = mode == RuleMode::classic;
        CAPTURE(classic);
        // Settings: the Remake leaves it out, and it is not counted as something that is missing.
        const RememberedRules own = read_remembered(registry, mode, {"fix.events.flux_test", zoom});
        CHECK(holds(own.enabled, zoom) == classic);
        CHECK(holds(own.enabled, "fix.events.flux_test"));
        CHECK(own.dropped == 0);
        const auto taken = validate_rule_options(registry, mode, {zoom, "fix.events.flux_test"});
        REQUIRE(taken.has_value());
        CHECK(*taken == (classic ? Ids{zoom, "fix.events.flux_test"} : Ids{"fix.events.flux_test"}));
        // Classic has it in "All" only; the Remake in nothing.
        CHECK_FALSE(holds(preset_options(registry, mode, RulePreset::recommended), zoom));
        CHECK(holds(preset_options(registry, mode, RulePreset::all), zoom) == classic);
    }
    CHECK(read_remembered(registry, RuleMode::remake, {"fix.events.flux_test", "fix.made.up"}).dropped == 1);
    // Saves and recordings of the Remake: the same game as without it.
    CHECK(read_saved_options(registry, {"fix.events.flux_test", zoom}) ==
          read_saved_options(registry, {"fix.events.flux_test"}));
}

TEST_CASE("remembered rules: a part of a switch that is off now stays only for who ticked it himself (#1062)",
          "[sim][rules]") {
    constexpr std::string_view kPart = "fix.colony.foreign_outpost_safe";
    const auto registry = rule_option_registry();
    // Games begun before, with a preset or a preset with a few taken away: the part goes off, all else stays.
    Ids batch137 = kList135;
    batch137.insert(batch137.end(), kSince135.begin(), kSince135.end());
    REQUIRE(holds(batch137, "fix.colony.base_needs_place"));
    const Ids today = preset_options(registry, RuleMode::remake, RulePreset::recommended);
    REQUIRE(holds(today, "fix.colony.base_needs_place"));
    for (const Ids& game :
         {batch137, today, without(today, {"fix.ui.score_icons", "fix.fleets.settlers_together"}),
          without(preset_options(registry, RuleMode::classic, RulePreset::all), {std::string{kPart}})}) {
        CAPTURE(game.size());
        const Ids now = read_saved_options(registry, game);
        CHECK_FALSE(holds(now, kPart));
        CHECK(holds(now, "fix.colony.base_needs_place"));
    }
    // Begun with "None" and ticked by hand: that player wanted it.
    const Ids ticked{"fix.colony.base_needs_place", "fix.ui.lone_repeat", "opt.galaxy.wide"};
    CHECK(holds(read_saved_options(registry, ticked), kPart));
    // The settings file of a program from before this switch names what is left out, the part not yet.
    Ids written = ticked;
    for (const std::string& id : today) {
        if (!holds(ticked, id)) {
            written.push_back("-" + id);
        }
    }
    CHECK(holds(read_remembered(registry, RuleMode::remake, written).enabled, kPart));
    // The old switch alone brings it back, no other one.
    CHECK_FALSE(holds(read_saved_options(registry, {"fix.ui.lone_repeat"}), kPart));
    CHECK_FALSE(holds(read_saved_options(registry, {}), kPart));
    // From now on a save and an own choice say it, on and off, whatever else they hold.
    for (const Ids& chosen :
         {Ids{"fix.colony.base_needs_place"}, Ids{"fix.colony.base_needs_place", std::string{kPart}}, today}) {
        CAPTURE(chosen.size(), holds(chosen, kPart));
        CHECK(holds(read_saved_options(registry, saved_options(registry, chosen)), kPart) == holds(chosen, kPart));
        for (const RuleMode mode : {RuleMode::classic, RuleMode::remake}) {
            const Ids kept = remembered_form(registry, mode, chosen);
            CHECK(holds(read_remembered(registry, mode, kept).enabled, kPart) == holds(chosen, kPart));
        }
    }
    CHECK(holds(saved_options(registry, {"fix.colony.base_needs_place"}), "-fix.colony.foreign_outpost_safe"));
    CHECK_FALSE(holds(saved_options(registry, today), "-fix.colony.foreign_outpost_safe"));  // nothing to say
}

TEST_CASE("remembered rules: a short list written by hand changes \"Recommended\" (#1491)", "[sim][rules]") {
    const auto registry = rule_option_registry();
    for (const RuleMode mode : {RuleMode::classic, RuleMode::remake}) {
        CAPTURE(mode == RuleMode::classic);
        const Ids recommended = preset_options(registry, mode, RulePreset::recommended);
        // What can be added: a rule change in the Remake, a repair beyond "Recommended" in Classic.
        std::string kAdd = "opt.combat.officers_help_fighters";
        if (mode == RuleMode::classic) {
            const Ids all = preset_options(registry, mode, RulePreset::all);
            kAdd = *std::ranges::find_if(all, [&](const std::string& id) { return !holds(recommended, id); });
        }
        REQUIRE_FALSE(holds(recommended, kAdd));
        // One taken out, one added: all other repairs stay.
        const std::string out = recommended.front();
        const RememberedRules less = read_remembered(registry, mode, {"-" + out});
        CHECK(less.enabled == without(recommended, {out}));
        CHECK(less.in_part);
        CHECK(less.newer.empty());
        const RememberedRules more = read_remembered(registry, mode, {kAdd});
        CHECK(more.enabled.size() == recommended.size() + 1);
        CHECK(holds(more.enabled, kAdd));
        CHECK(more.in_part);
        // Once accepted the program writes it in full, and it means the same.
        for (const Ids& chosen : {less.enabled, more.enabled}) {
            const RememberedRules again = read_remembered(registry, mode, remembered_form(registry, mode, chosen));
            CHECK(again.enabled == chosen);
            CHECK_FALSE(again.in_part);
        }
        // The word of a preset says what the list changes, also "None" for that rule alone.
        const RememberedRules alone = read_remembered(registry, mode, {"none", kAdd});
        CHECK(alone.enabled == Ids{kAdd});
        CHECK_FALSE(alone.in_part);
        CHECK(read_remembered(registry, mode, {"-" + out, "recommended"}).enabled == less.enabled);
        // What the program writes for a choice begun with "None" stays that choice.
        const RememberedRules ticked = read_remembered(registry, mode, remembered_form(registry, mode, Ids{kAdd}));
        CHECK(ticked.enabled == Ids{kAdd});
        CHECK_FALSE(ticked.in_part);
    }
    CHECK(read_remembered(registry, RuleMode::remake, {"-fix.made.up"}).enabled ==
          preset_options(registry, RuleMode::remake, RulePreset::recommended));
    // "None" and one tick of a version before #1027: a repair alone stays alone.
    CHECK_FALSE(read_remembered(registry, RuleMode::classic, {"fix.design.miniaturization_loop"}).in_part);
}

TEST_CASE("remembered rules: an own choice of mid-December is not taken for one written by hand (#1491)",
          "[sim][rules]") {
    // The Remake's "Recommended" of about 19 December, one repair switched off: no minus, the version wrote none.
    const Ids own{"fix.design.miniaturization_loop",
                  "fix.research.ai_pick_nothing_finishable",
                  "fix.popup.colony_ship_count",
                  "fix.research.chain_self_loop",
                  "fix.specials.claimed_system_keeps_planets",
                  "fix.combat.screen_independent_rules",
                  "fix.colony.repeat_cancel_after_purchase",
                  "fix.fleets.chain_bounds",
                  "fix.fleets.consumed_ship_revive",
                  "fix.ui.modem_info_button_disabled",
                  "fix.ui.no_false_vesa_message",
                  "fix.ui.no_last_race_button_multiplayer",
                  "fix.ui.race_selection_custom_button",
                  "fix.ui.redraw_bounds_checks",
                  "fix.galaxy.home_planet_minimum",
                  "fix.turn.economy_step_first",
                  "fix.combat.immobile_ship_end"};
    const RememberedRules read = read_remembered(rule_option_registry(), RuleMode::remake, own);
    CHECK_FALSE(read.in_part);
    CHECK_FALSE(holds(read.enabled, "fix.combat.explosion_draws"));
    CHECK(holds(read.enabled, "fix.combat.screen_independent_rules"));
    CHECK(holds(read.newer, "fix.combat.sphere_reach"));  // what came after is told as new, as before
}

// A Classic sidecar holds fix.* lines only and never says what is off: nothing is guessed from it (#1982).
TEST_CASE("remembered rules: a Classic game taken into the Remake has its ticks and what the Remake always did (#1982)",
          "[sim][rules]") {
    const auto registry = rule_option_registry();
    Ids always;
    for (const RuleOptionDef& d : registry) {
        if (d.remake_always) {
            always.emplace_back(d.id);
        }
    }
    std::ranges::sort(always);
    REQUIRE_FALSE(always.empty());
    CHECK(imported_options(registry, {}) == always);
    // Every single tick, so no switch brings another one along and none takes one away.
    for (const RuleOptionDef& d : registry) {
        if (!d.id.starts_with("fix.")) {
            continue;
        }
        CAPTURE(d.id);
        Ids want = always;
        if (!classic_only(d.id) && !std::ranges::binary_search(want, d.id)) {
            want.emplace_back(d.id);
            std::ranges::sort(want);
        }
        const Ids taken = imported_options(registry, {std::string{d.id}});
        CHECK(taken == want);
        // Saved as a game of the Remake and loaded again it is the same.
        CHECK(read_saved_options(registry, saved_options(registry, taken)) == taken);
    }
}
