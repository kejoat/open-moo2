// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/turn_record.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string_view>
#include <vector>

#include "job_memory.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kCheckDigits = 64;  // SHA-256 in hex

// Numbers of ships with a blank between them, each once; none for anything else.
std::optional<std::vector<int>> ship_numbers(std::string_view text) {
    std::vector<int> out;
    const char* at = text.data();
    const char* const end = at + text.size();
    while (true) {
        int ship = 0;
        const auto [next, ec] = std::from_chars(at, end, ship);
        if (ec != std::errc{} || ship < 0 || ship >= sim::kTacticalTurnList ||
            std::ranges::find(out, ship) != out.end()) {
            return std::nullopt;
        }
        out.push_back(ship);
        if (next == end) {
            return out;
        }
        if (*next != ' ') {
            return std::nullopt;
        }
        at = next + 1;
    }
}

// The numbers after a line's first word, all of them and nothing else.
template <std::size_t N>
std::optional<std::array<int, N>> numbers(std::string_view text) {
    std::array<int, N> out{};
    const char* at = text.data();
    const char* const end = at + text.size();
    for (std::size_t k = 0; k < N; ++k) {
        if (k > 0) {
            if (at == end || *at != ' ') {
                return std::nullopt;
            }
            ++at;
        }
        const auto [next, ec] = std::from_chars(at, end, out.at(k));
        if (ec != std::errc{}) {
            return std::nullopt;
        }
        at = next;
    }
    return at == end ? std::optional{out} : std::nullopt;
}

}  // namespace

// The checksum of a battle: what the rules have worked out. Texts are left out, so a battle goes on with the game data
// of another language too.
std::string battle_check(const sim::TacticalState& state, bool older) {
    constexpr int kNameBytes = 0x1E;  // at the start of a combat record
    sim::TacticalState s = state;
    for (int i = 0; i < s.combat.ships.count(); ++i) {
        for (int k = 0; k < kNameBytes; ++k) {
            s.combat.ships.w8(i, k, 0);
        }
    }
    for (sim::RecordTable* t : {&s.combat.players, &s.combat.leaders, &s.combat.ship_tab}) {
        *t = sim::RecordTable(1, 1);  // read by the battle; a leader's title is a text of the game data
    }
    const int empires = state.combat.players.count();
    const bool wide = sim::layout_of(state.combat.players).slots != sim::kLayout8.slots;  // not an empire
    if (!older && wide) {
        s.combat.players = sim::RecordTable(1, empires);  // the number says how long the lists per side are
    }
    std::string text = sim::format_tactical_state(s);
    for (const auto& [slot, aboard] : s.combat.fighters_aboard) {
        if (!older) {
            text += std::format("hangar {} {} {}\n", slot.first, slot.second, aboard);
        }
    }
    return sha256_hex(text);
}

std::vector<std::string> turn_record_lines(const Session& session) {
    if (!session.turn || session.game_is_classic()) {
        return {};
    }
    // What came out of a save goes into the next one, whatever the switch says now: a turn that waits for a file, and
    // one that is not yet where it was saved. That one runs from the first tick of its screen on, which a box over it
    // or a window closed at once puts off (#1182).
    const bool as_read = session.turn->kept || (session.turn->replaying && !session.turn->broken);
    if (!as_read && (!session.turn->waits || !session.comforts.save_in_battle)) {
        return {};
    }
    return format_turn_record(*session.turn);
}

std::vector<std::string> format_turn_record(const TurnRecord& r) {
    std::vector<std::string> out;
    out.push_back(std::format("options {}", pack_game_options(r.options)));
    std::string switches = "switches";
    for (const auto& field : kBattleSwitchFields) {
        switches += r.options.battle.*field.field ? " 1" : " 0";
    }
    out.push_back(std::move(switches));
    out.push_back(std::format("council-winner {}", r.council_winner));
    if (r.invader_prices) {
        out.push_back("invader-prices " + format_invader_prices(*r.invader_prices));
    }
    if (r.jobs) {
        out.push_back("jobs " + jobs_text(*r.jobs));
    }
    for (const int battle : r.calculated) {
        out.push_back(std::format("calculated {}", battle));
    }
    for (const TurnStep& s : r.steps) {
        switch (s.kind) {
            case TurnStep::Kind::answer:
                out.push_back(std::format("answer {} {} {}", s.question, s.answer.first, s.answer.second));
                break;
            case TurnStep::Kind::drop:
                out.emplace_back("drop");
                break;
            case TurnStep::Kind::battle: {
                out.emplace_back("battle");
                const std::vector<std::string> moves = s.moves->lines();
                out.insert(out.end(), moves.begin(), moves.end());
                if (s.given_up) {
                    out.emplace_back("given-up");
                }
                if (s.moves->open_boxes > 0 && &s == &r.steps.back()) {
                    out.push_back(std::format("boxes {}", s.moves->open_boxes));
                }
                if (!s.moves->to_wait.empty() && &s == &r.steps.back()) {
                    std::string waiting = "to-wait";
                    for (const int ship : s.moves->to_wait) {
                        waiting += std::format(" {}", ship);
                    }
                    out.push_back(std::move(waiting));
                }
                if (const sim::TacticalCameraMemory& view = s.moves->camera; view[0] != 0 && &s == &r.steps.back()) {
                    // The rows' numbers only from a taller screen: the line of a screen with 480 rows stays as it was.
                    const bool tall = view[sim::kTacticalCameraColumns] != 0;
                    std::string camera = "camera";
                    for (std::size_t k = 0; k < (tall ? view.size() : sim::kTacticalCameraColumns); ++k) {
                        camera += std::format(" {}", view.at(k));
                    }
                    out.push_back(std::move(camera));
                }
                break;
            }
        }
    }
    if (r.told) {
        out.emplace_back("told");
    }
    const bool as_read = r.kept || r.replaying;  // the turn stands nowhere yet: the checksum is the one it came with
    if (const std::string check = r.check && !as_read ? r.check() : r.saved_check; !check.empty()) {
        out.push_back("check " + check);
    }
    OPENMOO2_LOG_DEBUG("app", "waiting turn: {} steps, {} lines", r.steps.size(), out.size());
    return out;
}

Expected<TurnRecord, std::string> parse_turn_record(std::span<const std::string> lines) {
    TurnRecord r;
    r.again = true;
    std::size_t n = 0;
    const auto bad = [&n](std::string_view what) {
        return Unexpected<std::string>{std::format("waiting turn, line {}: {}", n, what)};
    };
    for (const std::string& line : lines) {
        ++n;
        const std::string_view all = line;
        const std::size_t blank = all.find(' ');
        const std::string_view word = all.substr(0, blank);
        const std::string_view rest = blank == std::string_view::npos ? std::string_view{} : all.substr(blank + 1);
        TurnStep* const battle =
            !r.steps.empty() && r.steps.back().kind == TurnStep::Kind::battle ? &r.steps.back() : nullptr;
        if (word == "options") {
            const auto v = numbers<1>(rest);
            if (!v || (*v)[0] < 0 || (*v)[0] > 0xFFFF) {
                return bad("the switches are no number");
            }
            unpack_game_options(static_cast<std::uint16_t>((*v)[0]), r.options);
        } else if (word == "switches") {
            const auto v = numbers<kBattleSwitchFields.size()>(rest);
            if (!v) {
                return bad("the switches of the battle are no numbers");
            }
            for (std::size_t k = 0; k < v->size(); ++k) {
                r.options.battle.*kBattleSwitchFields.at(k).field = v->at(k) != 0;
            }
        } else if (word == "council-winner") {
            const auto v = numbers<1>(rest);
            if (!v || (*v)[0] < -1 || (*v)[0] >= sim::kMostEmpires) {
                return bad("no empire");
            }
            r.council_winner = (*v)[0];
        } else if (word == "invader-prices") {
            r.invader_prices = parse_invader_prices(std::string{rest});
            if (!r.invader_prices) {
                return bad("not the invaders' tables");
            }
        } else if (word == "jobs") {
            r.jobs = jobs_from_text(rest);
            if (!r.jobs) {
                return bad("not the remembered job values");
            }
        } else if (word == "calculated") {
            const auto v = numbers<1>(rest);
            if (!v || (*v)[0] <= (r.calculated.empty() ? 0 : r.calculated.back())) {
                return bad("expected the number of a later battle");
            }
            r.calculated.push_back((*v)[0]);
        } else if (word == "answer") {
            const auto v = numbers<3>(rest);
            if (!v) {
                return bad("an answer needs three numbers");
            }
            r.steps.push_back({.question = (*v)[0], .answer = {(*v)[1], (*v)[2]}});
        } else if (all == "drop") {
            r.steps.push_back({.kind = TurnStep::Kind::drop});
        } else if (all == "battle") {
            r.steps.push_back({.kind = TurnStep::Kind::battle, .moves = std::make_shared<sim::TacticalMoves>()});
        } else if (all == "given-up" && battle != nullptr) {
            battle->given_up = true;
        } else if (word == "boxes" && battle != nullptr) {
            const auto v = numbers<1>(rest);
            if (!v || (*v)[0] < 1) {  // no limit: as many as shuttles arrive in one step; what is shown is counted anew
                return bad("no number of boxes");
            }
            battle->moves->open_boxes = (*v)[0];
        } else if (word == "to-wait" && battle != nullptr) {
            const auto ships = ship_numbers(rest);
            if (!ships) {
                return bad("no numbers of ships");
            }
            battle->moves->to_wait = *ships;
        } else if (word == "camera" && battle != nullptr) {
            sim::TacticalCameraMemory& view = battle->moves->camera;
            if (const auto columns = numbers<sim::kTacticalCameraColumns>(rest)) {
                view = {};
                std::ranges::copy(*columns, view.begin());
            } else if (const auto all_of_it = numbers<std::tuple_size_v<sim::TacticalCameraMemory>>(rest)) {
                view = *all_of_it;
            } else {
                return bad("the view needs 9 or 15 numbers");
            }
        } else if (all == "told") {
            r.told = true;
        } else if (word == "check") {
            if (rest.size() != kCheckDigits) {
                return bad("the checksum has another length");
            }
            r.saved_check = rest;
        } else if (battle == nullptr || !battle->moves->read(line)) {
            return bad("unknown");
        }
    }
    if (n == 0) {
        return Unexpected<std::string>{"waiting turn: no lines"};
    }
    return r;
}

}  // namespace openmoo2::app
