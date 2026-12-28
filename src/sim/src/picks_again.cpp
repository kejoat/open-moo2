// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Race picks chosen again (issue #261): the rules of the screen, the order and its text form.
#include "openmoo2/sim/picks_again.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "command_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {
namespace {

// Group and ability indexes with their own rules.
constexpr std::size_t kFoodGroup = 1;
constexpr std::size_t kRockEater = 9;
// The home world picks: the planet is what it is.
constexpr std::size_t kFirstHomePick = 4, kLastHomePick = 7;

// Player record: the picks in use, the ones chosen again (first byte = the government), "chose again" and "in use".
constexpr int kPicks = 0x89F, kPicksNext = 0x8BE, kChoseAgain = 0x8DD;
constexpr int kTech62 = 0x155;
constexpr std::uint8_t kTechKnown = 3;
// The byte before the original's table of prices, read for the first trait under the first government.
constexpr int kPriceBeforeTable = 0;

}  // namespace

Expected<PicksAgainRules, std::string> PicksAgainRules::from_rule_file(const RuleFile& file) {
    PicksAgainRules r;
    auto race = RaceRules::from_rule_file(file);
    if (!race) {
        return Unexpected{race.error()};
    }
    r.race = *race;
    OPENMOO2_TRY(rule_read::row(file, "newgame.pick_remap", r.amount, -128, 127));
    OPENMOO2_LOG_TRACE("sim", "picks again: rules read");
    return r;
}
// A record stores amounts in the stat groups, the screen the option 1..3; these two convert.

CustomRace race_of_record(const PicksAgainRules& rules, const std::array<std::int8_t, kPickBytes>& bytes) noexcept {
    std::array<std::int8_t, kPickBytes> picks = bytes;
    for (std::size_t k = 1; k <= kStatGroups; ++k) {
        picks[k] = 0;
        for (std::size_t value = 1; value <= 3; ++value) {
            if (bytes[k] != 0 && bytes[k] == rules.amount[3 * k + value]) {
                picks[k] = static_cast<std::int8_t>(value);
                break;
            }
        }
    }
    return CustomRace::from_picks(picks);
}

std::array<std::int8_t, kPickBytes> record_of_race(const PicksAgainRules& rules, const CustomRace& race) noexcept {
    std::array<std::int8_t, kPickBytes> bytes = race.to_picks();
    for (std::size_t k = 1; k <= kStatGroups; ++k) {
        if (bytes[k] != 0) {
            bytes[k] = static_cast<std::int8_t>(rules.amount[3 * k + static_cast<std::size_t>(bytes[k])]);
        }
    }
    return bytes;
}
// The score percentage the picks left give.

int PicksAgain::score_percent(const RaceRules& rules) const noexcept {
    // As the final score counts: the original's 10 and the 4, whatever budget the race was made with.
    const int counted = picks_left(rules) + kCustomRaceBudget - now_.limits.picks;
    if (now_.limits.score_from_original) {
        return 100 + 10 * std::max(0, counted);  // never below 100 %, as the final score
    }
    return std::max(0, 100 + 10 * counted);
}

bool PicksAgain::way_back(const RaceRules& rules) const noexcept {
    PicksAgain copy = *this;
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (copy.now_.ability[a] && !owned_.ability[a] && rules.ability_cost[a] >= 0) {
            (void)copy.click_ability(rules, a);
        }
    }
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        if (copy.now_.stat[g] != 0 && copy.now_.stat[g] != owned_.stat[g]) {
            (void)copy.click_stat(rules, g, copy.now_.stat[g] - 1U);
        }
    }
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (!copy.now_.ability[a] && owned_.ability[a] && rules.ability_cost[a] < 0) {
            (void)copy.click_ability(rules, a);
        }
    }
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        if (owned_.stat[g] != 0 && copy.now_.stat[g] != owned_.stat[g] && rules.stat_cost[g][owned_.stat[g] - 1U] < 0) {
            (void)copy.click_stat(rules, g, owned_.stat[g] - 1U);
        }
    }
    return copy.acceptable(rules);
}

bool PicksAgain::begin_again_if_stuck(const RaceRules& rules) noexcept {
    if (acceptable(rules) || way_back(rules)) {
        return false;
    }
    now_ = owned_;
    return true;
}
// Which options the screen offers on top of the picks owned.

bool PicksAgain::stat_open(const RaceRules& rules, std::size_t group, std::size_t option) const noexcept {
    const std::size_t have = owned_.stat[group];
    const int cost = rules.stat_cost[group][option];
    const bool offered = (cost < 0 && have == 1) || (cost > 0 && (have <= option + 1 || now_.stat[group] > have));
    return offered && cost - owned_price(rules, group) <= start_;
}

// What the owned step of a trait cost. The original (0x5B220 to 0x5B23A) reads the choice one byte too early.
int PicksAgain::owned_price(const RaceRules& rules, std::size_t group) const noexcept {
    const std::size_t have = owned_.stat[group];
    if (have == 0) {
        return 0;
    }
    if (fix_owned_price_) {
        return rules.stat_cost[group][have - 1];
    }
    constexpr int kSteps = 3;
    const int before = group == 0 ? 2 * owned_.government : owned_.stat[group - 1];  // the government is kept doubled
    const int at = static_cast<int>(group) * kSteps + before - 1;
    return at < 0 ? kPriceBeforeTable
                  : rules.stat_cost[static_cast<std::size_t>(at / kSteps)][static_cast<std::size_t>(at % kSteps)];
}

bool PicksAgain::ability_open(const RaceRules& rules, std::size_t index) const noexcept {
    const int cost = rules.ability_cost[index];
    if ((index >= kFirstHomePick && index <= kLastHomePick) || (cost < 0 && !owned_.ability[index]) ||
        (cost > 0 && owned_.ability[index])) {
        return false;
    }
    return cost <= start_;
}
// How each option is drawn.

PickLook PicksAgain::stat_look(const RaceRules& rules, std::size_t group, std::size_t option) const noexcept {
    if (now_.stat[group] == option + 1) {
        return PickLook::selected;
    }
    return stat_open(rules, group, option) ? now_.stat_look(rules, group, option, kPicksAgainBonus)
                                           : PickLook::disabled;
}

PickLook PicksAgain::government_look(const RaceRules& rules, std::size_t index) const noexcept {
    return now_.government_look(rules, index, kPicksAgainBonus);
}

PickLook PicksAgain::ability_look(const RaceRules& rules, std::size_t index) const noexcept {
    if (now_.ability[index]) {
        return PickLook::selected;
    }
    return ability_open(rules, index) ? now_.ability_look(rules, index, kPicksAgainBonus) : PickLook::disabled;
}
// A click on a stat or ability, limited to what the screen offers.

CustomRace::Click PicksAgain::click_stat(const RaceRules& rules, std::size_t group, std::size_t option,
                                         CustomRace* applied) noexcept {
    if (!stat_open(rules, group, option)) {
        return CustomRace::Click::done;
    }
    if (applied != nullptr) {
        *applied = now_;
    }
    auto result = CustomRace::Click::done;
    if (group == kFoodGroup && now_.ability[kRockEater]) {
        result = CustomRace::Click::refused_rock_eater;
        now_.stat[group] = 0;
    } else {
        result = now_.click_stat(rules, group, option);
    }
    // Also after a refusal: an owned food bonus comes back although the rock-eater ability is taken (as the original).
    if (owned_.stat[group] > now_.stat[group] && rules.stat_cost[group][option] >= 0) {
        now_.stat[group] = owned_.stat[group];
    }
    return result;
}

CustomRace::Click PicksAgain::click_ability(const RaceRules& rules, std::size_t index, CustomRace* applied) noexcept {
    if (!ability_open(rules, index)) {
        return CustomRace::Click::done;
    }
    if (now_.ability[index] && rules.ability_cost[index] < 0) {
        return CustomRace::Click::done;  // a penalty goes only by taking its opposite
    }
    return now_.click_ability(rules, index, applied);
}
// Replays clicks to see whether the screen can reach the wanted race from the owned one.

bool picks_again_possible(const RaceRules& rules, const CustomRace& owned, const CustomRace& wanted,
                          bool fix_owned_price) noexcept {
    PicksAgain screen{rules, owned, fix_owned_price};
    if (wanted.government != owned.government) {
        return false;
    }
    // Abilities first: taking one may drop its opposite or the food picks. An owned opposite that has to go needs the
    // click on this one, even when this one is not wanted either; a second click then drops it again.
    const auto click = [&](std::size_t a) { (void)screen.click_ability(rules, a); };
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        const std::size_t other = CustomRace::opposite(a);
        const bool drops_opposite = other < kAbilityOptions && owned.ability[other] && !wanted.ability[other];
        const bool drops_food = a == kRockEater && owned.stat[kFoodGroup] > 1 && wanted.stat[kFoodGroup] == 0;
        if (!owned.ability[a] && (drops_opposite || drops_food)) {
            click(a);
        }
    }
    for (std::size_t a = 0; a < kAbilityOptions; ++a) {
        if (screen.race().ability[a] != wanted.ability[a]) {
            click(a);
        }
    }
    for (std::size_t g = 0; g < kStatGroups; ++g) {
        // One click is always enough, but not always the one on the wanted option (food beside the rock-eater ability).
        for (std::size_t o = 0; o < rules.stat_cost[g].size() && screen.race().stat[g] != wanted.stat[g]; ++o) {
            PicksAgain next = screen;
            (void)next.click_stat(rules, g, o);
            if (next.race().stat[g] == wanted.stat[g]) {
                screen = next;
            }
        }
    }
    return screen.race() == wanted && screen.acceptable(rules);
}
// The race an empire may still change: needs the technology (byte 0x155 = 3) and no earlier choice.

std::optional<CustomRace> pending_picks_again(const TurnState& state, const PicksAgainRules& rules, PlayerId player) {
    const int me = static_cast<int>(player);
    if (me >= state.num_players || state.players.u8(me, kTech62) != kTechKnown ||
        state.players.u8(me, kChoseAgain) != 0) {
        return std::nullopt;
    }
    std::array<std::int8_t, kPickBytes> bytes{};
    for (std::size_t k = 0; k < kPickBytes; ++k) {
        bytes[k] = static_cast<std::int8_t>(state.players.i8(me, kPicks + static_cast<int>(k)));
    }
    bytes[0] = static_cast<std::int8_t>(bytes[0] & 0xE);  // an advanced government counts as its first form
    CustomRace owned = race_of_record(rules, bytes);
    // Another budget than the original's (the rule, a campaign, a mod's prices): a race keeps what it left of it,
    // never more than of 10 picks, and one that spent more has nothing left, not less than nothing. Without that the
    // screen, which has no other way out, could not be accepted. The original's races spend 10 at most.
    const int spent = kCustomRaceBudget - owned.picks_left(rules.race);
    if (rules.creation_picks || spent > kCustomRaceBudget) {
        const int budget = std::min(rules.creation_picks.value_or(kCustomRaceBudget), kCustomRaceBudget);
        owned.limits.picks = std::max(spent, budget);
        owned.limits.score_from_original = true;
    }
    // What the race gave back can be taken back again (a campaign allows more than the original's 10).
    owned.limits.give_back = std::max(kCustomRacePenaltyLimit, owned.penalties(rules.race));
    return owned;
}
// The order: checks the picks and stores them for the next turn.

CommandResult apply_picks_again(TurnState& ts, const TurnRules& rules, PlayerId player, const ChoosePicksAgain& order) {
    const auto no = [](CommandRefusal why, std::string message) {
        return CommandResult{.refusal = why, .message = std::move(message)};
    };
    const int me = static_cast<int>(player);
    if (me >= ts.num_players) {
        return no(CommandRefusal::unknown_player, std::format("empire {} is not in the game", me));
    }
    const PicksAgainRules& r = rules.picks_again;
    const auto owned = pending_picks_again(ts, r, player);
    if (!owned) {
        return no(CommandRefusal::not_possible, std::format("empire {} cannot choose race picks now", me));
    }
    CustomRace wanted = CustomRace::from_picks(order.picks);
    wanted.limits = owned->limits;  // the order carries the picks alone
    if (wanted.to_picks() != order.picks || !picks_again_possible(r.race, *owned, wanted, r.fix_owned_price)) {
        return no(CommandRefusal::bad_picks,
                  std::format("the screen does not offer these race picks to empire {} (picks left {})", me,
                              wanted.picks_left(r.race) + kPicksAgainBonus));
    }
    const auto bytes = record_of_race(r, wanted);
    for (std::size_t k = 0; k < kPickBytes; ++k) {
        ts.players.w8(me, kPicksNext + static_cast<int>(k), static_cast<std::uint8_t>(bytes[k]));
    }
    ts.players.w8(me, kChoseAgain, 1);
    OPENMOO2_LOG_DEBUG("sim", "picks again: empire {} chose new race picks", me);
    return {};
}
// The order's text form and its parser.

std::string picks_again_text(PlayerId player, const ChoosePicksAgain& order) {
    std::string out = std::format("race-picks {}", player);
    for (const std::int8_t p : order.picks) {
        out += std::format(" {}", static_cast<int>(p));
    }
    return out;
}

Expected<Command, std::string> parse_picks_again(const std::vector<std::string_view>& words) {
    if (words.size() != 2 + kPickBytes) {
        return Unexpected<std::string>{std::format("command \"race-picks\" needs {} words after the name, found {}",
                                                   1 + kPickBytes, words.size() - 1)};
    }
    const auto number = [](std::string_view text, int lo, int hi) -> std::optional<int> {
        int v = 0;
        const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
        return ec == std::errc{} && end == text.data() + text.size() && v >= lo && v <= hi ? std::optional{v}
                                                                                           : std::nullopt;
    };
    const auto player = number(words[1], 0, kMostEmpires - 1);
    if (!player) {
        return Unexpected<std::string>{
            std::format("player \"{}\" is not a number in 0..{}", words[1], kMostEmpires - 1)};
    }
    ChoosePicksAgain order;
    for (std::size_t k = 0; k < kPickBytes; ++k) {
        const auto v = number(words[2 + k], -1, 6);
        if (!v) {
            return Unexpected<std::string>{std::format("pick {} \"{}\" is not a number in -1..6", k, words[2 + k])};
        }
        order.picks[k] = static_cast<std::int8_t>(*v);
    }
    return Command{.player = static_cast<PlayerId>(*player), .order = order};
}

}  // namespace openmoo2::sim
