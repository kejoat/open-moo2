// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/tactical_moves.hpp"

#include <algorithm>
#include <charconv>
#include <optional>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
namespace {

using Kind = TacticalMove::Kind;

// The words of the text form; `order` is followed by the order's own words.
struct Word {
    Kind kind;
    std::string_view word;
};
constexpr std::array<Word, 9> kWords{{{Kind::step, "step"},
                                      {Kind::order, "order"},
                                      {Kind::stop_auto, "stop-auto"},
                                      {Kind::missile_warning, "missile-warning"},
                                      {Kind::speed, "speed"},
                                      {Kind::shields, "shields"},
                                      {Kind::legal_boxes, "legal-boxes"},
                                      {Kind::grid, "grid"},
                                      {Kind::super_fast, "super-fast"}}};

// A whole text as a number.
template <class T>
std::optional<T> number(std::string_view text) {
    T out{};
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
    return ec == std::errc{} && end == text.data() + text.size() ? std::optional<T>{out} : std::nullopt;
}

}  // namespace

void TacticalMoves::add(const TacticalMove& move) {
    if (!list.empty() && list.back().same(move) && list.back().times <= kTacticalMaxMoves - move.times) {
        list.back().times += move.times;
    } else {
        list.push_back(move);
    }
}

std::vector<std::string> TacticalMoves::lines() const {
    std::vector<std::string> out;
    out.reserve(list.size());
    for (const TacticalMove& m : list) {
        std::string line{std::ranges::find(kWords, m.kind, &Word::kind)->word};
        if (m.kind == Kind::order) {
            line += " " + format_tactical_order(m.order);
        } else if (m.kind != Kind::step) {
            line += " " + std::to_string(m.value);
        }
        if (m.kind == Kind::step) {
            line += " " + std::to_string(m.times);
        } else if (m.times != 1) {
            line += " x" + std::to_string(m.times);
        }
        out.push_back(std::move(line));
    }
    return out;
}

bool TacticalMoves::read(std::string_view line) {
    const std::size_t blank = line.find(' ');
    const auto word = std::ranges::find(kWords, line.substr(0, blank), &Word::word);
    if (word == kWords.end() || blank == std::string_view::npos) {
        return false;
    }
    TacticalMove move{.kind = word->kind};
    std::string_view rest = line.substr(blank + 1);
    if (move.kind == Kind::step) {
        const auto times = number<std::uint32_t>(rest);
        move.times = times.value_or(0);
    } else {
        if (const std::size_t x = rest.rfind(" x"); x != std::string_view::npos) {
            move.times = number<std::uint32_t>(rest.substr(x + 2)).value_or(0);
            rest = rest.substr(0, x);
        }
        if (move.kind == Kind::order) {
            const auto order = parse_tactical_order(rest);
            if (!order) {
                return false;
            }
            move.order = *order;
        } else {
            const auto value = number<int>(rest);
            if (!value || *value < 0 || *value > kLayout13.code(SpecialOwner::monster_5) ||
                (move.kind != Kind::stop_auto && *value > 1)) {
                return false;
            }
            move.value = *value;
        }
    }
    if (move.times == 0 || move.times > kTacticalMaxMoves) {
        return false;
    }
    list.push_back(move);
    return true;
}

TacticalRefusal give_order(TacticalBattle& battle, const TacticalOrder& order) {
    using Order = TacticalOrder::Kind;
    const TacticalRefusal refusal = battle.order(order);
    const bool report = (order.kind == Order::raid || order.kind == Order::capture) && refusal == TacticalRefusal::none;
    if ((report || tactical_refusal_shown(refusal)) && battle.waiting()) {
        battle.fill_grid(battle.state().current);  // once more after the message window (docs/re/tactical-boarding.md)
    }
    return refusal;
}

void set_battle_switch(TacticalState& state, TacticalMove::Kind which, bool on) {
    if (which == Kind::missile_warning) {
        state.impact_test = on ? 1 : 0;
    } else if (which == Kind::speed) {
        state.super_fast = on ? 1 : 0;
    } else if (which == Kind::shields) {
        state.saved_cc = on ? 1 : 0;
    } else if (which == Kind::super_fast) {
        state.fast_forward = on ? 1 : 0;
    }
}

PlayedMoves play_moves(TacticalBattle& battle, const TacticalMoves& moves, int max_rounds, PlayedMoves played,
                       const std::function<void()>& before_last) {
    std::uint64_t done = 0;
    // One move; false when the battle cannot have had it.
    const auto play = [&](const TacticalMove& m) {
        switch (m.kind) {
            case Kind::step:
                if (battle.step() == TacticalBattle::Step::round_over) {
                    played.result = battle.round_result();
                    ++played.rounds;
                }
                return true;
            case Kind::order:
                return battle.waiting() && (give_order(battle, m.order), true);
            case Kind::stop_auto:
                battle.stop_auto(m.value);
                return true;
            case Kind::legal_boxes:
                played.legal_boxes = m.value != 0;
                return true;
            case Kind::grid:
                played.grid = m.value != 0;
                return true;
            case Kind::missile_warning:
            case Kind::speed:
            case Kind::shields:
            case Kind::super_fast:
                set_battle_switch(battle.state(), m.kind, m.value != 0);
                return true;
        }
        return false;
    };
    // Only a step or an order brings a report; AUTO switched off or a switch of the panel can come while it waits.
    const auto acts = std::ranges::find_if(moves.list.rbegin(), moves.list.rend(), [](const TacticalMove& m) {
        return m.kind == Kind::step || m.kind == Kind::order;
    });
    const TacticalMove* const last = acts == moves.list.rend() ? nullptr : &*acts;
    for (const TacticalMove& m : moves.list) {
        for (std::uint32_t n = 0; n < m.times; ++n) {
            if (before_last && &m == last && n + 1 == m.times) {
                before_last();
            }
            if (played.ended || ++done > kTacticalMaxMoves || !play(m)) {
                played.problem = "move " + std::to_string(done) + " (" + TacticalMoves{.list = {m}}.lines().front() +
                                 ") does not fit the battle" + (played.ended ? ", which is over" : "");
                return played;
            }
            played.ended = played.result != 0 || played.rounds >= max_rounds || !battle.unsupported().empty();
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "battle: {} moves played again, {} rounds, result {}, over {}", done, played.rounds,
                       played.result, played.ended);
    return played;
}

}  // namespace openmoo2::sim
