// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leader orders as commands (docs/design/commands.md, issue #247): application, text form and parser. The rules are
// in leader_orders.cpp.
#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <string>
#include <utility>

#include "command_support.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
namespace {

// The leader refusal as a command refusal.
CommandRefusal refusal_of(LeaderRefusal r) {
    switch (r) {
        case LeaderRefusal::none:
            return CommandRefusal::none;
        case LeaderRefusal::bad_leader:
            return CommandRefusal::bad_leader;
        case LeaderRefusal::not_possible:
            return CommandRefusal::not_possible;
        case LeaderRefusal::cannot_afford:
            return CommandRefusal::cannot_afford;
        case LeaderRefusal::bad_ship:
            return CommandRefusal::bad_ship;
        case LeaderRefusal::bad_star:
            return CommandRefusal::bad_star;
    }
    return CommandRefusal::not_possible;
}

constexpr int kGalacticLore = 0xE75;  // the empire sees everything

// Runs on a copy: a step in the middle can be refused, and a refused order must leave the state alone.
template <class Fn>
CommandResult all_or_nothing(TurnState& ts, const TurnRules& rules, PlayerId player, Fn fn) {
    TurnState work = ts;
    LeaderOrderResult r = fn(work);
    if (r.ok()) {
        const int p = static_cast<int>(player);
        if (p == work.current_player && work.players.u8(p, kGalacticLore) != ts.players.u8(p, kGalacticLore)) {
            refresh_owner_marks(work, rules);
        }
        ts = std::move(work);
    }
    CommandResult out;
    out.refusal = refusal_of(r.refusal);
    out.message = std::move(r.message);
    out.bc = r.bc;
    return out;
}

// The words of the text form.
struct ActionName {
    std::string_view word;
    LeaderAction action;
};
constexpr std::array<ActionName, 5> kActions{{{"hire", LeaderAction::hire},
                                              {"pool", LeaderAction::pool},
                                              {"dismiss", LeaderAction::dismiss},
                                              {"assign", LeaderAction::assign},
                                              {"ask", LeaderAction::ask}}};

Expected<int, std::string> number(std::string_view text, std::string_view what, int hi) {
    int v = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
    if (ec != std::errc{} || end != text.data() + text.size() || v < 0 || v > hi) {
        return Unexpected<std::string>{std::format("{} \"{}\" is not a number in 0..{}", what, text, hi)};
    }
    return v;
}

}  // namespace

// The two leader commands.
CommandResult apply_leader_orders(TurnState& ts, const TurnRules& rules, PlayerId player, const LeaderOrders& order) {
    return all_or_nothing(ts, rules, player,
                          [&](TurnState& work) { return run_leader_steps(work, rules, player, order.steps, true); });
}

CommandResult apply_leader_answer(TurnState& ts, const TurnRules& rules, PlayerId player,
                                  const AnswerLeaderOffer& order) {
    return all_or_nothing(ts, rules, player,
                          [&](TurnState& work) { return answer_leader_offer(work, rules, player, order.accept); });
}

// "leaders player action leader [target] ..."
std::string leader_orders_text(PlayerId player, const LeaderOrders& order) {
    std::string out = std::format("leaders {}", player);
    for (const LeaderStep& step : order.steps) {
        out += std::format(" {} {}", kActions[static_cast<std::size_t>(step.action)].word, step.leader);
        if (step.action == LeaderAction::assign) {
            out += std::format(" {}", step.target);
        }
    }
    return out;
}

// Reads the two leader commands.
Expected<Command, std::string> parse_leader_command(const std::vector<std::string_view>& words) {
    const std::string_view kind = words.front();
    if (words.size() < (kind == "leader-offer" ? 3U : 2U)) {
        return Unexpected<std::string>{
            std::format("command \"{}\" needs more words, found {}", kind, words.size() - 1)};
    }
    Command out;
    auto player = number(words[1], "player", kMostEmpires - 1);
    if (!player) {
        return Unexpected<std::string>{player.error()};
    }
    out.player = static_cast<PlayerId>(*player);
    if (kind == "leader-offer") {
        auto yes = number(words[2], "answer", 1);
        if (!yes || words.size() != 3) {
            return Unexpected<std::string>{!yes ? yes.error() : "command \"leader-offer\" needs 2 words"};
        }
        out.order = AnswerLeaderOffer{.accept = *yes == 1};
        return out;
    }
    LeaderOrders order;
    for (std::size_t w = 2; w < words.size();) {
        const auto found =
            std::find_if(kActions.begin(), kActions.end(), [&](const ActionName& a) { return a.word == words[w]; });
        if (found == kActions.end()) {
            return Unexpected<std::string>{
                std::format("leaders: \"{}\" is not one of hire, pool, dismiss, assign, ask", words[w])};
        }
        const std::size_t need = found->action == LeaderAction::assign ? 2 : 1;
        if (w + need >= words.size()) {
            return Unexpected<std::string>{std::format("leaders: \"{}\" needs {} number(s)", words[w], need)};
        }
        auto leader = number(words[w + 1], "leader", kLeaderSlotCount - 1);
        if (!leader) {
            return Unexpected<std::string>{leader.error()};
        }
        LeaderStep step{.action = found->action, .leader = static_cast<std::uint8_t>(*leader)};
        if (need == 2) {
            auto target = number(words[w + 2], "ship or star", kMostShipSlots - 1);
            if (!target) {
                return Unexpected<std::string>{target.error()};
            }
            step.target = static_cast<std::uint16_t>(*target);
        }
        order.steps.push_back(step);
        w += 1 + need;
    }
    out.order = std::move(order);
    return out;
}

}  // namespace openmoo2::sim
