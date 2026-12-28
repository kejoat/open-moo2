// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Remembered rules: writes a choice as a word or as its ids, reads it back, and knows the presets of older versions.
#include "openmoo2/sim/remembered_rules.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"

namespace openmoo2::sim {
namespace {

constexpr char kLeftOut = '-';  // before a recommended id that the player does not want

// The switches one version brought: Classic's "Recommended" had the first ones, its "All" both. The Remake's
// "Recommended" had both without the one held back. Ids with spaces between them.
struct OldStep {
    std::string_view classic{};
    std::string_view others{};
};

// Every version that wrote a choice as a list of ids (2026-12-17 to 2026-12-24), oldest first. This table is closed:
// a preset is kept as its word since #1027, so a new switch never needs a line here.
constexpr std::array<OldStep, 16> kOldSteps{{
    {"fix.design.miniaturization_loop fix.research.ai_pick_nothing_finishable fix.popup.colony_ship_count "
     "fix.research.chain_self_loop fix.specials.claimed_system_keeps_planets",
     ""},
    {"", "fix.combat.explosion_draws fix.combat.screen_independent_rules"},
    {"fix.colony.repeat_cancel_after_purchase fix.fleets.chain_bounds fix.fleets.consumed_ship_revive "
     "fix.ui.modem_info_button_disabled fix.ui.no_false_vesa_message fix.ui.no_last_race_button_multiplayer "
     "fix.ui.race_selection_custom_button fix.ui.redraw_bounds_checks",
     "fix.galaxy.home_planet_minimum fix.turn.economy_step_first"},
    {"fix.combat.immobile_ship_end", ""},
    {"", "fix.economy.job_memory fix.invaders.tables_in_save"},
    {"fix.combat.out_of_range_reads",
     "fix.ai.colony_worth_flags fix.combat.damage_quirks fix.design.tech_of_player_zero fix.galaxy.generator_quirks "
     "fix.galaxy.nebula_kind_repeat fix.newgame.advanced_start_lists fix.research.ai_quirks "
     "opt.combat.special_destroys_with_initiative"},
    {"fix.popup.freighter_box", ""},
    {"fix.ui.no_transport_text fix.ui.panel_after_order", ""},
    {"fix.popup.colony_numbers", ""},
    {"fix.ui.battle_report_names", ""},
    {"fix.ui.panel_place", ""},
    {"fix.ui.score_icons", ""},
    {"fix.ui.list_put_back fix.ui.queue_moves", ""},
    {"fix.ui.load_list_month fix.ui.load_slot_number", ""},
    {"fix.combat.battle_signs",
     "fix.combat.black_hole_retreat fix.combat.broken_weapon_fires fix.combat.capture_crew fix.combat.captured_retreat "
     "fix.combat.jump_breaks_beam fix.combat.jump_reach fix.combat.planet_range fix.combat.raid_last_system "
     "fix.combat.ship_without_shots fix.combat.sphere_reach fix.combat.system_exact_damage "
     "fix.combat.turn_missile_warning fix.invaders.bomb_arc"},
    {"fix.colony.base_needs_place fix.colony.bought_item_locked fix.colony.settler_job_check "
     "fix.design.refit_condition fix.fleets.settlers_together fix.ui.lone_repeat fix.ui.points_after_landing "
     "fix.ui.repeat_cost_shown fix.ui.research_turns",
     "fix.colony.garrison_limit fix.colony.spy_without_room fix.diplomacy.surrender_technologies "
     "fix.economy.food_from_production fix.economy.scrap_count fix.galaxy.lone_wormhole fix.galaxy.nebula_mark "
     "fix.galaxy.neighbour_promise fix.research.first_turn_points fix.research.repair_tech_offer "
     "opt.ui.refit_price_shown"},
}};
constexpr std::string_view kOldHeldBack = "fix.colony.garrison_limit";  // never in the Remake's "Recommended"

// A part of a switch that became a switch of its own and is off now. Whoever had ticked the old one himself keeps the
// part.
struct SplitOff {
    std::string_view id{};
    std::string_view from{};
};
constexpr std::array<SplitOff, 1> kSplitOff{
    {{"fix.colony.foreign_outpost_safe", "fix.colony.base_needs_place"}}};  // #1062

// Calls `use` for every id of a line of the table.
template <class Use>
void each_id(std::string_view line, Use use) {
    while (!line.empty()) {
        const std::size_t space = std::min(line.find(' '), line.size());
        use(line.substr(0, space));
        line.remove_prefix(std::min(space + 1, line.size()));
    }
}

bool has(const std::vector<std::string>& ids, std::string_view id) {
    return std::ranges::find(ids, id) != ids.end();
}

// The preset a list of ids was in the version that wrote it, if it was one.
std::optional<RulePreset> old_preset(RuleMode mode, std::vector<std::string> ids) {
    std::ranges::sort(ids);
    std::vector<std::string> recommended;
    std::vector<std::string> all;  // Classic only
    const auto same = [&ids](std::vector<std::string> preset) {
        std::ranges::sort(preset);
        return preset == ids;
    };
    for (const OldStep& step : kOldSteps) {
        each_id(step.classic, [&](std::string_view id) {
            recommended.emplace_back(id);
            all.emplace_back(id);
        });
        each_id(step.others, [&](std::string_view id) {
            if (mode == RuleMode::remake && id != kOldHeldBack) {
                recommended.emplace_back(id);
            } else if (mode == RuleMode::classic && id.starts_with("fix.")) {
                all.emplace_back(id);
            }
        });
        if (same(recommended)) {
            return RulePreset::recommended;
        }
        if (mode == RuleMode::classic && same(all)) {
            return RulePreset::all;
        }
    }
    return std::nullopt;
}

// The preset a remembered choice names: its word, nothing at all ("None"), or a list that was a preset once.
std::optional<RulePreset> named_preset(RuleMode mode, const std::vector<std::string>& remembered) {
    if (remembered.empty()) {
        return RulePreset::none;
    }
    if (remembered.size() == 1) {
        for (const RulePreset preset : {RulePreset::none, RulePreset::recommended, RulePreset::all}) {
            if (remembered.front() == to_string(preset) && (preset != RulePreset::all || mode == RuleMode::classic)) {
                return preset;
            }
        }
    }
    return old_preset(mode, remembered);
}

// Takes the words of presets out of a list and says which stood there last.
std::optional<RulePreset> take_preset_words(RuleMode mode, std::vector<std::string>& list) {
    std::optional<RulePreset> out;
    std::erase_if(list, [&](const std::string& entry) {
        for (const RulePreset preset : {RulePreset::none, RulePreset::recommended, RulePreset::all}) {
            if (entry == to_string(preset) && (preset != RulePreset::all || mode == RuleMode::classic)) {
                out = preset;
                return true;
            }
        }
        return false;
    });
    return out;
}

// The switches of a preset, without those the list takes out with a minus and with those it adds.
std::vector<std::string> changed_preset(std::span<const RuleOptionDef> registry, RuleMode mode, RulePreset base,
                                        const std::vector<std::string>& changes) {
    std::vector<std::string> out = preset_options(registry, mode, base);
    for (const std::string& entry : changes) {
        if (entry.starts_with(kLeftOut)) {
            std::erase(out, entry.substr(1));
        } else if (!has(out, entry)) {
            out.push_back(entry);
        }
    }
    return out;
}

// The ids of the table up to the newest one that `ids` has; empty when it has none. A list that does not say what it
// leaves out knew at least these.
std::vector<std::string> known_to_old_list(const std::vector<std::string>& ids) {
    std::vector<std::string> known;
    std::vector<std::string> until_now;
    for (const OldStep& step : kOldSteps) {
        bool newest = false;
        for (const std::string_view line : {step.classic, step.others}) {
            each_id(line, [&](std::string_view id) {
                until_now.emplace_back(id);
                newest = newest || has(ids, id);
            });
        }
        if (newest) {
            known = until_now;
        }
    }
    return known;
}

// Whether the program cannot have written this list as a complete choice: it names every recommended repair, on or
// with a minus, and this one says nothing about more than half of the old quiet ones (#1491). A list from before #1027
// had no minus and knew only the repairs up to its newest one, so it is measured against those; one of quiet repairs
// only is what "None" and a few ticks left, and stays.
bool written_in_part(std::span<const RuleOptionDef> registry, const std::vector<std::string>& list) {
    const std::vector<std::string> known = known_to_old_list(list);  // empty: the list has no date
    std::size_t quiet = 0;
    std::size_t named = 0;
    std::vector<std::string_view> old_quiet;
    for (const OldStep& step : kOldSteps) {
        each_id(step.classic, [&](std::string_view id) {
            old_quiet.push_back(id);
            if (find_rule_option(registry, id) != nullptr && (known.empty() || has(known, id))) {
                ++quiet;
                named += has(list, id) || has(list, kLeftOut + std::string{id}) ? 1U : 0U;
            }
        });
    }
    const bool other = std::ranges::any_of(list, [&](const std::string& entry) {
        return std::ranges::find(old_quiet, std::string_view{entry}) == old_quiet.end();  // also one with a minus
    });
    return other && 2 * named < quiet;
}

bool in_table(std::string_view id) {
    bool found = false;
    for (const OldStep& step : kOldSteps) {
        each_id(step.classic, [&](std::string_view other) { found = found || other == id; });
        each_id(step.others, [&](std::string_view other) { found = found || other == id; });
    }
    return found;
}

// Did the player begin with nothing and tick the switches of this list himself? Every preset but "None" has the quiet
// repairs of the table, and one that lost a few of them still has most; a list without half of them began empty.
bool ticked_by_hand(const std::vector<std::string>& on) {
    std::size_t quiet = 0;
    std::size_t taken = 0;
    for (const OldStep& step : kOldSteps) {
        each_id(step.classic, [&](std::string_view id) {
            ++quiet;
            taken += has(on, id) ? 1U : 0U;
        });
    }
    return 2 * taken < quiet;
}

// One of the parts of kSplitOff: a list names it for a reason of its own.
bool split_off(std::string_view id) {
    return std::ranges::any_of(kSplitOff, [id](const SplitOff& part) { return part.id == id; });
}

// The split-off parts that a list with these switches would get back, because it does not say that they are off.
std::vector<std::string> unsaid_parts(std::span<const RuleOptionDef> registry, const std::vector<std::string>& on) {
    std::vector<std::string> out;
    for (const SplitOff& part : kSplitOff) {
        if (find_rule_option(registry, part.id) != nullptr && has(on, part.from) && !has(on, part.id) &&
            ticked_by_hand(on)) {
            out.emplace_back(part.id);
        }
    }
    return out;
}

// The entries of a list: what it switches on, and what it knows and leaves out.
struct Entries {
    std::vector<std::string> on{};
    std::vector<std::string> known{};
};

Entries entries_of(const std::vector<std::string>& list) {
    Entries out;
    for (const std::string& entry : list) {
        if (entry.starts_with(kLeftOut)) {
            out.known.push_back(entry.substr(1));
        } else {
            out.on.push_back(entry);
        }
    }
    if (out.known.empty()) {
        out.known = known_to_old_list(out.on);
    }
    return out;
}

// Switches on what the Remake always did and the list does not know; true when there was something.
bool add_always(std::span<const RuleOptionDef> registry, Entries& list) {
    const std::size_t before = list.on.size();
    for (const RuleOptionDef& d : registry) {
        if (d.remake_always && !has(list.on, d.id) && !has(list.known, d.id)) {
            list.on.emplace_back(d.id);
        }
    }
    return list.on.size() != before;
}

// The same for the parts of a switch that the player had ticked himself.
bool add_split_off(std::span<const RuleOptionDef> registry, Entries& list) {
    bool added = false;
    for (std::string& id : unsaid_parts(registry, list.on)) {
        if (!has(list.known, id)) {
            list.on.push_back(std::move(id));
            added = true;
        }
    }
    return added;
}

// What a load takes of the names in a file: each once, and only so many that this program does not know. Our own
// switches come to them, and a save has room for 1024 names: a game that was loaded can be saved again (#1064).
std::vector<std::string> usable_names(std::span<const RuleOptionDef> registry, const std::vector<std::string>& saved) {
    constexpr std::size_t kMostUnknown = 512;
    std::vector<std::string> out;
    std::set<std::string_view> seen;
    std::size_t unknown = 0;
    for (const std::string& entry : saved) {
        std::string_view id = entry;
        if (id.starts_with(kLeftOut)) {
            id.remove_prefix(1);
        }
        const bool room = find_rule_option(registry, id) != nullptr || unknown < kMostUnknown;
        if (!room || !seen.insert(entry).second) {
            continue;
        }
        unknown += find_rule_option(registry, id) == nullptr ? std::size_t{1} : std::size_t{0};
        out.push_back(entry);
    }
    if (out.size() < saved.size()) {
        OPENMOO2_LOG_WARN("sim", "rules of the save: {} of {} names stand there twice or are too many unknown ones",
                          saved.size() - out.size(), saved.size());
    }
    return out;
}

}  // namespace

std::vector<std::string> remembered_form(std::span<const RuleOptionDef> registry, RuleMode mode,
                                         const std::vector<std::string>& enabled) {
    const RulePreset preset = detect_preset(registry, mode, enabled);
    if (preset != RulePreset::custom) {
        return {std::string{to_string(preset)}};
    }
    std::vector<std::string> out = enabled;
    for (const std::string& id : preset_options(registry, mode, RulePreset::recommended)) {
        if (!has(enabled, id)) {
            out.push_back(kLeftOut + id);
        }
    }
    for (const std::string& id : unsaid_parts(registry, enabled)) {
        out.push_back(kLeftOut + id);
    }
    std::ranges::sort(out);
    return out;
}

RememberedRules read_remembered(std::span<const RuleOptionDef> registry, RuleMode mode,
                                const std::vector<std::string>& remembered) {
    RememberedRules out;
    if (const auto preset = named_preset(mode, remembered)) {
        out.enabled = preset_options(registry, mode, *preset);
        OPENMOO2_LOG_DEBUG("sim", "remembered rules: preset {}, {} options on", to_string(*preset), out.enabled.size());
        return out;
    }
    // Changes to a preset: with its word in the list, or written by hand and naming only a few rules.
    std::vector<std::string> changes = remembered;
    std::optional<RulePreset> base = take_preset_words(mode, changes);
    if (!base && written_in_part(registry, changes)) {
        base = RulePreset::recommended;
        out.in_part = true;
    }
    if (base) {
        renew_shapes(changes);  // the wide galaxies of before (#1430)
        out.enabled =
            sanitize_rule_options(registry, mode, changed_preset(registry, mode, *base, changes), &out.dropped);
        OPENMOO2_LOG_DEBUG("sim", "remembered rules: {} changes to preset {}, {} options on", changes.size(),
                           to_string(*base), out.enabled.size());
        return out;
    }
    // An own choice. A list that knows none of the old ids does not tell when it was written: none of them is new then.
    Entries list = entries_of(remembered);
    renew_shapes(list.on);
    const bool undated = list.known.empty();
    (void)add_split_off(registry, list);  // first: it looks at what the player ticked
    if (mode == RuleMode::remake) {
        (void)add_always(registry, list);
    }
    out.enabled = sanitize_rule_options(registry, mode, std::move(list.on), &out.dropped);
    for (std::string& id : preset_options(registry, mode, RulePreset::recommended)) {
        if (!has(out.enabled, id) && !(undated ? in_table(id) : has(list.known, id))) {
            out.newer.push_back(std::move(id));
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "remembered rules: own choice, {} options on, {} recommended ones are newer",
                       out.enabled.size(), out.newer.size());
    return out;
}

std::vector<std::string> saved_options(std::span<const RuleOptionDef> registry, const std::vector<std::string>& enabled,
                                       const std::vector<std::string>& newer) {
    std::vector<std::string> out = enabled;
    const std::vector<std::string> recommended = preset_options(registry, RuleMode::remake, RulePreset::recommended);
    for (const RuleOptionDef& d : registry) {
        const bool worth_saying = d.remake_always || std::ranges::binary_search(recommended, d.id);
        if (worth_saying && !has(enabled, d.id) && !has(newer, d.id)) {
            out.push_back(kLeftOut + std::string{d.id});
        }
    }
    for (const std::string& id : unsaid_parts(registry, enabled)) {
        out.push_back(kLeftOut + id);
    }
    return out;
}

std::vector<std::string> newer_options(std::span<const RuleOptionDef> registry,
                                       const std::vector<std::string>& in_the_file) {
    const std::vector<std::string> on = read_saved_options(registry, in_the_file);
    Entries list = entries_of(usable_names(registry, in_the_file));
    // Does the list say what it leaves out? Before #1094 only what the Remake always did was named.
    const bool says_all = std::ranges::any_of(list.known, [&](const std::string& id) {
        const RuleOptionDef* d = find_rule_option(registry, id);
        return d != nullptr && !d->remake_always && !split_off(id);
    });
    if (!says_all) {
        if (ticked_by_hand(list.on)) {
            return {};
        }
        std::ranges::move(known_to_old_list(list.on), std::back_inserter(list.known));
    }
    std::vector<std::string> out = preset_options(registry, RuleMode::remake, RulePreset::recommended);
    std::erase_if(out, [&](const std::string& id) { return has(on, id) || has(list.known, id); });
    return out;
}

std::vector<std::string> read_saved_options(std::span<const RuleOptionDef> registry,
                                            const std::vector<std::string>& in_the_file) {
    const std::vector<std::string> saved = usable_names(registry, in_the_file);
    Entries list = entries_of(saved);
    std::erase_if(list.on, classic_only);
    const std::size_t named = list.on.size();
    const bool parts = add_split_off(registry, list);  // before the others: it looks at what the player ticked
    if (add_always(registry, list) || parts) {
        std::ranges::sort(list.on);
        OPENMOO2_LOG_INFO("sim", "rules of the save: {} switches it does not know are on, as the game had it",
                          list.on.size() - named);
    }
    // What a newer program has off says nothing here, but it goes back into the save (#936).
    for (const std::string& entry : saved) {
        if (entry.starts_with(kLeftOut) && find_rule_option(registry, entry.substr(1)) == nullptr) {
            list.on.push_back(entry);
        }
    }
    return std::move(list.on);
}

std::vector<std::string> imported_options(std::span<const RuleOptionDef> registry,
                                          const std::vector<std::string>& classic) {
    std::vector<std::string> out = usable_names(registry, classic);
    std::erase_if(out, classic_only);
    for (const RuleOptionDef& d : registry) {
        if (d.remake_always && !has(out, d.id)) {
            out.emplace_back(d.id);
        }
    }
    std::ranges::sort(out);
    return out;
}

}  // namespace openmoo2::sim
