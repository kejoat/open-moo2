// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The script of a map: answers, orders and moments (script.hpp).
#include "openmoo2/campaign/script.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <exception>
#include <format>
#include <new>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/scripting/lua_engine.hpp"
#include "script_names.hpp"

namespace openmoo2::campaign {
namespace {

using scripting::Command;
using scripting::Event;
using scripting::Function;
using scripting::Value;

constexpr std::array<std::string_view, 5> kFaultNames{"none", "error", "instructions", "memory", "machine"};
constexpr std::size_t kMostFirstTexts = 8;

std::vector<std::string_view> words_of(std::string_view line) {
    std::vector<std::string_view> out;
    while (!line.empty() && out.size() < 10) {
        const std::size_t space = std::min(line.find(' '), line.size());
        out.push_back(line.substr(0, space));
        line.remove_prefix(std::min(space + 1, line.size()));
    }
    return out;
}

// A whole number from 0 to `most`.
bool to_number(std::string_view s, std::int64_t most, std::int64_t& out) {
    const auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), out);
    return !s.empty() && error == std::errc{} && end == s.data() + s.size() && out >= 0 && out <= most;
}

std::optional<Event> event_named(std::string_view name) {
    for (std::size_t i = 0; i < scripting::kEventCount; ++i) {
        if (to_string(static_cast<Event>(i)) == name) {
            return static_cast<Event>(i);
        }
    }
    return std::nullopt;
}

}  // namespace

const std::string* script_of(const Package& package) noexcept {
    return package.campaign.script.empty() ? nullptr : package.files.find(package.campaign.script);
}

std::string script_mark(const Package& package) {
    const std::string* text = script_of(package);
    return text == nullptr ? std::string{} : sha256_hex(*text);
}

// ---- lines of a save ----

std::vector<std::string> script_lines(const ScriptRun& run) {
    std::vector<std::string> out;
    if (run.mark.empty()) {
        return out;
    }
    const scripting::ScriptState& s = run.state;
    // A date before the start of a game (a changed save) gives a turn below 0, which counts nothing.
    out.push_back(std::format("script {} {} {} {} {} {} {}", run.mark, kScriptRules,
                              run.end == ScriptEnd::other_program ? "ended" : "runs", std::max<std::int64_t>(s.turn, 0),
                              s.instructions, s.messages, s.commands));
    if (s.stop) {
        out.push_back(std::format("script_stop {} {} {}",
                                  kFaultNames[static_cast<std::size_t>(s.stop->fault) % kFaultNames.size()],
                                  to_string(s.stop->event), std::max<std::int64_t>(s.stop->turn, 0)));
    }
    for (const std::string& text : run.first_texts) {
        out.push_back(std::format("script_text {}", text));
    }
    return out;
}

ScriptRun parse_script(std::span<const std::string> lines, const Package& package) {
    constexpr std::int64_t kMostTurns = 1'000'000'000, kMostCount = 1'000'000'000;
    ScriptRun out;
    std::int64_t rules = 0;
    bool readable = true;
    const std::string* const text = script_of(package);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto w = words_of(lines[i]);
        const std::string_view key = w.empty() ? std::string_view{} : w.front();
        if (!key.starts_with("script")) {
            continue;
        }
        bool ok = false;
        std::int64_t turn = 0, instructions = 0, messages = 0, commands = 0;
        if (key == "script" && out.mark.empty() && w.size() == 8) {
            ok = w[1].size() == 64 && w[1].find_first_not_of("0123456789abcdef") == std::string_view::npos &&
                 to_number(w[2], kMostCount, rules) && (w[3] == "runs" || w[3] == "ended") &&
                 to_number(w[4], kMostTurns, turn) && to_number(w[5], kMostCount, instructions) &&
                 to_number(w[6], kMostCount, messages) && to_number(w[7], kMostCount, commands);
            if (ok) {
                out.mark = w[1];
                out.end = w[3] == "ended" ? ScriptEnd::other_program : ScriptEnd::none;
                out.state = {.turn = turn,
                             .instructions = static_cast<std::uint64_t>(instructions),
                             .messages = static_cast<std::uint32_t>(messages),
                             .commands = static_cast<std::uint32_t>(commands)};
            }
        } else if (key == "script_stop" && !out.mark.empty() && !out.state.stop && w.size() == 4) {
            const auto fault = std::ranges::find(kFaultNames, w[1]);
            const auto event = event_named(w[2]);
            ok = fault != kFaultNames.end() && fault != kFaultNames.begin() && event &&
                 to_number(w[3], kMostTurns, turn);
            if (ok) {
                out.state.stop = scripting::ScriptStop{
                    .fault = static_cast<scripting::Fault>(fault - kFaultNames.begin()), .event = *event, .turn = turn};
                out.end = out.end == ScriptEnd::none ? ScriptEnd::fault : out.end;
            }
        } else if (key == "script_text" && !out.mark.empty() && out.first_texts.size() < kMostFirstTexts &&
                   w.size() == 2 && w[1].size() <= kMaxKeyLength) {
            out.first_texts.emplace_back(w[1]);
            ok = true;
        }
        if (!ok) {
            OPENMOO2_LOG_WARN("campaign", "map line {}: \"{}\" is no state of a script", i + 1,
                              log::untrusted(lines[i], 80));
            readable = false;
        }
    }
    if (text == nullptr) {
        out = {.mark = std::move(out.mark), .end = out.end};  // empty = the campaign has none
    }
    // Another text, or other prices: from here on it would do something else than it did. The game goes on without it.
    if (text == nullptr && out.mark.empty()) {
        return out;
    }
    const bool same_text = text != nullptr && out.mark == script_mark(package);
    if (!readable || !same_text || rules != kScriptRules || !scripting::check_script_text(*text).empty()) {
        OPENMOO2_LOG_WARN("campaign",
                          "the script of the save ends: its rules have the number {}, here it is {}; text {}, lines {}",
                          rules, kScriptRules, same_text ? "the same" : "another one", readable ? "good" : "damaged");
        out.mark = text != nullptr ? script_mark(package) : out.mark;
        out.ended_now = out.end == ScriptEnd::none;
        out.end = out.ended_now ? ScriptEnd::other_program : out.end;
    }
    return out;
}

// ---- answers and orders ----

// The seam to the closed room: every name is looked up here, every number asked for its place in the game's tables.
class MapScript::Access final : public scripting::CampaignAccess {
public:
    Access(const ScriptedMap& map, sim::MissionState& state) : map_(map), state_(state) {}

    // What the next event works on. `step` = null during a battle: then `kept` takes the orders.
    void set(const sim::TurnState& game, sim::TurnState* open, sim::MissionStep* step, const sim::TurnRules* rules,
             std::int64_t turn, bool begins) {
        game_ = &game;
        open_ = open;
        step_ = step;
        rules_ = rules;
        turn_ = turn;
        begins_ = begins;
        owners_.clear();
    }
    std::vector<sim::CampaignOrder> kept{};

    Expected<Value, std::string> ask(Function question, std::span<const Value> args) const override {
        const scripting::Param& row = scripting::info(question).result;
        switch (question) {
            case Function::turn:
                return Value{turn_};
            case Function::map:
                return Value{map_.station.id};
            case Function::difficulty:
                return Value{std::string{to_string(map_.level)}};
            default:
                break;
        }
        auto c = condition_of(names_, question, args);
        if (!c) {
            return Unexpected{c.error().en};
        }
        if (question == Function::goal_state) {
            constexpr std::array<std::string_view, 3> kStates{"open", "reached", "failed"};
            if (c->index < 0) {
                return Value{std::string{kStates[2]}};  // not on the map with these answers at the start
            }
            const auto& goal = state_.goals.at(static_cast<std::size_t>(c->index));
            return Value{std::string{kStates[static_cast<std::size_t>(goal.state) % kStates.size()]}};
        }
        if (question == Function::treaty) {
            return Value{treaty_of(*c)};
        }
        std::int64_t value = 0;
        if (question == Function::systems) {
            value = std::ranges::count(owners(), c->who);
        } else if (question == Function::owns_star) {
            value = c->star >= 0 && static_cast<std::size_t>(c->star) < owners().size() &&
                            owners()[static_cast<std::size_t>(c->star)] == c->who
                        ? 1
                        : 0;
        } else if (question == Function::fleet_strength) {
            value = sim::fleet_strength(*game_, c->who);
        } else {
            value = sim::condition_value(*game_, map_.mission, state_, *c);
        }
        if (row.kind == scripting::Kind::boolean) {
            return Value{value != 0};
        }
        return Value{std::clamp(value, row.min, row.max)};  // the game can hold more than a script is told
    }

    std::string refusal(const Command& command) const override {
        const auto order = order_of(names_, command);
        if (!order) {
            return order.error().en;
        }
        if (begins_ && sim::ends_map(map_.mission, *order)) {
            return "the map cannot end before its first turn is over";
        }
        return sim::campaign_order_fault(*game_, map_.mission, state_, *order);
    }

    std::string apply(const Command& command) override {
        if (std::string why = refusal(command); !why.empty()) {
            return why;  // an order before it has changed what this one hangs on
        }
        sim::CampaignOrder order = *order_of(names_, command);
        const bool at_once = command.function == Function::set_flag || command.function == Function::add;
        if (step_ == nullptr && !at_once) {
            kept.push_back(std::move(order));
            return {};
        }
        owners_.clear();
        if (step_ == nullptr) {
            sim::change_variable(map_.mission, state_, order);  // the tables of the game are lent to the battles
            return {};
        }
        return map_.carry_out ? map_.carry_out(*open_, state_, order, *step_)
                              : sim::carry_out_order(*open_, map_.mission, state_, order, *step_, rules_);
    }

private:
    [[nodiscard]] const std::vector<int>& owners() const {
        if (owners_.empty()) {
            owners_ = sim::star_owners(*game_);
        }
        return owners_;
    }
    // The strongest that there is: a pact before the treaties that can stand beside it.
    [[nodiscard]] std::string treaty_of(sim::MissionCondition c) const {
        for (const auto& [kind, name] :
             {std::pair{sim::TreatyKind::alliance, "alliance"},
              std::pair{sim::TreatyKind::non_aggression, "non_aggression"}, std::pair{sim::TreatyKind::trade, "trade"},
              std::pair{sim::TreatyKind::research, "research"}}) {
            c.treaty = kind;
            if (sim::condition_value(*game_, map_.mission, state_, c) != 0) {
                return name;
            }
        }
        return "none";
    }

    const ScriptedMap& map_;
    ScriptNames names_{map_.package, map_.station};
    sim::MissionState& state_;
    const sim::TurnState* game_ = nullptr;
    sim::TurnState* open_ = nullptr;
    sim::MissionStep* step_ = nullptr;
    const sim::TurnRules* rules_ = nullptr;
    std::int64_t turn_ = 0;
    bool begins_ = false;
    mutable std::vector<int> owners_{};  // of this event: a script may ask ten thousand times
};

// ---- the moments ----

struct MapScript::Parts {
    Parts(const ScriptedMap& m, sim::MissionState& s, ScriptRun& r) : map(m), state(s), run(r), access(map, s) {}
    ScriptedMap map;
    sim::MissionState& state;
    ScriptRun& run;
    std::unique_ptr<scripting::ScriptEngine> engine{};
    Access access;
    scripting::ScriptHost host{};
    std::string start_fault{};
    std::string machine_fault{};
    bool told_enough = false;   // the battles of this turn have had their part of the work
    bool stop_to_tell = false;  // it was stopped in a battle: told after the turn

    [[nodiscard]] bool wants(Event event) const noexcept { return machine_fault.empty() && host.wants(event); }

    // Tells the script; `step` = null during a battle.
    void tell(const scripting::EventInfo& event, const sim::TurnState& game, sim::TurnState* open,
              sim::MissionStep* step, const sim::TurnRules* rules, bool begins = false) {
        if (!wants(event.event)) {
            return;
        }
        access.set(game, open, step, rules, event.turn, begins);
        host.notify(event, access);
        if (host.state().stop && host.state().stop->fault == scripting::Fault::machine) {
            machine_fault = host.detail();  // the turn does not count, so nothing is noted
            return;
        }
        run.state = host.state();
        if (run.state.stop) {
            run.end = ScriptEnd::fault;
            stop_to_tell = step == nullptr;
            if (step != nullptr) {
                step->news.push_back({.kind = sim::MissionNews::Kind::script_stopped});
            }
        } else if (step != nullptr && !begins) {
            sim::settle_mission(map.mission, state);
        }
    }

    // The script has ended without a word of the host: it did not start, or one of its orders from a battle failed.
    void end(scripting::Fault fault, Event event, std::int64_t turn) {
        run.end = ScriptEnd::fault;
        run.state.stop = scripting::ScriptStop{.fault = fault, .event = event, .turn = turn};
        host.restore(run.state);  // it hears nothing more
        stop_to_tell = true;
    }

    // Tells the player once that the script has ended, before everything else that a step tells.
    void tell_stop(sim::MissionStep& step) {
        if (std::exchange(stop_to_tell, false)) {
            step.news.insert(step.news.begin(), {.kind = sim::MissionNews::Kind::script_stopped});
        }
    }

    // The orders the script gave during the battles, each whole or not at all. One that fails ends the script as an
    // order from any other moment does; want of memory is the PC's, and the turn does not count.
    void carry_out_kept(sim::TurnState& game, sim::MissionStep& step, const sim::TurnRules* rules) {
        const std::int64_t turn = sim::mission_turn(game);
        for (const sim::CampaignOrder& order : std::exchange(access.kept, {})) {
            try {
                const std::string why = map.carry_out
                                            ? map.carry_out(game, state, order, step)
                                            : sim::carry_out_order(game, map.mission, state, order, step, rules);
                if (!why.empty()) {
                    ++step.refused;
                    OPENMOO2_LOG_WARN("campaign", "script: order {} of a battle not carried out in turn {}: {}",
                                      static_cast<int>(order.kind), turn, why);
                }
            } catch (const std::bad_alloc&) {
                machine_fault = "this PC has no memory left";
                return;
            } catch (const std::exception& error) {
                OPENMOO2_LOG_ERROR("campaign", "script: order {} of a battle failed in turn {}, the script ends: {}",
                                   static_cast<int>(order.kind), turn, log::untrusted(error.what(), 300));
                end(scripting::Fault::error, Event::battle_start, turn);
                return;
            }
        }
    }

    // `goal_reached` for every goal that is reached now and was not before.
    void tell_goals(const std::vector<sim::GoalProgress>& before, std::int64_t turn, sim::TurnState& game,
                    sim::MissionStep& step, const sim::TurnRules* rules, bool begins) {
        std::vector<std::string> reached;
        for (std::size_t i = 0; i < state.goals.size() && i < map.station.map.goals.size(); ++i) {
            const bool was = i < before.size() && before[i].state == sim::GoalState::reached;
            if (!was && state.goals[i].state == sim::GoalState::reached) {
                reached.push_back(map.station.map.goals[i].id);
            }
        }
        for (const std::string& goal : reached) {
            tell({.event = Event::goal_reached, .turn = turn, .goal = goal}, game, &game, &step, rules, begins);
        }
    }

    // Who fights where, with the author's names.
    [[nodiscard]] scripting::EventInfo battle(Event event, const sim::TurnState& game,
                                              const sim::BattleFight& fight) const {
        const Map& m = map.station.map;
        const auto empire = [&](int number) -> std::string {
            const auto found = std::ranges::find_if(m.empires, [&](const Empire& e) {
                return number < game.num_players && is_id(e.id) && empire_number(m, e.id) == number;
            });
            return found == m.empires.end() ? std::string{} : found->id;
        };
        const auto place = std::ranges::find(m.places, fight.star, &Place::star);
        return {.event = event,
                .turn = sim::mission_turn(game) + 1,
                .place = place == m.places.end() ? std::string{} : place->id,
                .attacker = empire(fight.attacker),
                .defender = empire(fight.defender)};
    }
    // Whether one more moment of a battle is told in this turn.
    bool battle_told(std::int64_t turn) {
        if (!host.half_used(turn)) {
            return true;
        }
        if (!std::exchange(told_enough, true)) {
            OPENMOO2_LOG_INFO("campaign",
                              "script: turn {}: the battles have used half of what a turn may use; no more of them are "
                              "told, so that enough is left for the end of the turn",
                              turn);
        }
        return false;
    }
};

MapScript::MapScript(const ScriptedMap& map, sim::MissionState& state, ScriptRun& run)
    : p_(std::make_unique<Parts>(map, state, run)) {
    const std::string* text = script_of(map.package);
    if (!run.runs() || text == nullptr) {
        return;
    }
    p_->engine = scripting::make_lua_engine();
    if (const std::string why = p_->host.start(map.mode, *text, *p_->engine); !why.empty()) {
        const std::string words = p_->host.detail().empty() ? why : p_->host.detail();
        p_->start_fault = p_->host.start_fault() == scripting::Fault::machine
                              ? std::format("{}: {}", kScriptFile, words)
                              : script_problem(words).sentence();
        OPENMOO2_LOG_ERROR("campaign", "the script does not start: {}", p_->start_fault);
        if (p_->host.start_fault() == scripting::Fault::machine) {
            p_->machine_fault = words;
        } else if (p_->host.start_fault() != scripting::Fault::none) {  // none: Classic
            p_->end(p_->host.start_fault(), Event::turn_start, run.state.turn);
        }
        return;
    }
    p_->host.restore(run.state);
}
MapScript::~MapScript() = default;

const std::string& MapScript::start_fault() const noexcept {
    return p_->start_fault;
}
const std::string& MapScript::machine_fault() const noexcept {
    return p_->machine_fault;
}

sim::MissionStep MapScript::begin(sim::TurnState& game, const sim::TurnRules* rules) {
    const std::vector<sim::GoalProgress> before = p_->state.goals;
    sim::MissionStep step = sim::begin_mission(game, p_->map.mission, p_->state, rules);
    const std::int64_t turn = sim::mission_turn(game) + 1;
    p_->tell_stop(step);
    p_->tell_goals(before, turn, game, step, rules, true);
    p_->tell({.event = Event::turn_start, .turn = turn}, game, &game, &step, rules, true);
    for (const sim::MissionNews& news : step.news) {
        if (news.script && p_->run.first_texts.size() < kMostFirstTexts) {
            p_->run.first_texts.push_back(news.text);
        }
    }
    return step;
}

void MapScript::battle_begins(const sim::TurnState& game, const sim::BattleFight& fight) {
    if (p_->wants(Event::battle_start)) {
        const scripting::EventInfo event = p_->battle(Event::battle_start, game, fight);
        if (p_->battle_told(event.turn)) {
            p_->tell(event, game, nullptr, nullptr, nullptr);
        }
    }
}

void MapScript::battle_fought(const sim::TurnState& game, const sim::BattleFight& fight, int rounds) {
    if (!p_->wants(Event::battle_round)) {
        return;
    }
    scripting::EventInfo event = p_->battle(Event::battle_round, game, fight);
    for (int round = 1; round <= std::min(rounds, kMostRoundsTold) && p_->wants(Event::battle_round); ++round) {
        if (!p_->battle_told(event.turn)) {
            return;
        }
        event.round = round;
        p_->tell(event, game, nullptr, nullptr, nullptr);
    }
}

sim::MissionStep MapScript::end_turn(sim::TurnState& game, sim::UsualEnd usual, const sim::TurnRules* rules) {
    Parts& p = *p_;
    const bool goes_on = p.state.result.empty();
    std::vector<sim::GoalProgress> before = p.state.goals;
    sim::MissionStep step =
        sim::evaluate_mission(game, p.map.mission, p.state, usual, rules, [&](sim::MissionStep& first) {
            p.carry_out_kept(game, first, rules);
            before = p.state.goals;  // a goal the script's own order of a battle ended is not told back (#2336)
        });
    p.tell_stop(step);
    if (!goes_on) {
        return step;
    }
    const std::int64_t turn = sim::mission_turn(game);
    p.tell_goals(before, turn, game, step, rules, false);
    p.tell({.event = Event::turn_end, .turn = turn}, game, &game, &step, rules);
    if (p.state.result.empty()) {
        p.tell({.event = Event::turn_start, .turn = turn + 1}, game, &game, &step, rules);
    }
    return step;
}

}  // namespace openmoo2::campaign
