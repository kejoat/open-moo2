// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Orders of a mod's script for the player (#2847, docs/design/scripting.md section 13; Remake only): the two switches
// with which he allows them, the one place that turns what a script has named into an order of the game, and the way
// back. Every order goes through issue_command(), as a click does; no script ever holds a text of an order or the
// number of a record.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mod_order_facts.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/undo.hpp"
#include "openmoo2/mods/window.hpp"

namespace openmoo2::app {

// ---- what he allows ----

// In the order of mods::kOrderMoments: behind a button, and by itself at the start of his turn.
enum class OrderSwitch : std::uint8_t { press, my_turn };

// Whether he has allowed it for exactly this text of the mod (its mark): a new version begins with both off. Kept in
// his settings, never in a save.
[[nodiscard]] bool may_order(const Session& session, const mods::Mod& mod, OrderSwitch which);
void switch_orders(Session& session, const mods::Mod& mod, OrderSwitch which, bool on);
// The question before the second one is switched on, in his language (UTF-8); the title of the mod stands over it.
[[nodiscard]] std::string own_turn_question(const Session& session);
// Whether a script of this game may act by itself: the map shows a sign.
[[nodiscard]] bool mod_acts_by_itself(const Session& session);

// ---- orders ----

// The word of the line that stands in the journal of a game behind the orders of a mod:
// "<date> mod-orders <mod> <number of orders> <press, my_turn or agreed>". No reader takes it for an order.
inline constexpr std::string_view kModOrders = "mod-orders";

// What became of the orders of one press or of one start of a turn.
struct ModOrders {
    struct Line {
        std::string text{};  // what it does in words of the program, UTF-8
        bool given = false;
    };
    std::size_t script = 0;  // place in Session::mod_scripts
    bool by_itself = false;
    std::vector<Line> lines{};  // without those that would have changed nothing
    std::size_t given = 0;
    std::int64_t spent = 0, left = 0;  // BC for purchases, and what is in store now
    std::string warning{};  // what he reads first: a press leads to debts or famine, or a mod was stopped for that
    std::string instead{};  // a sentence of the program: the script had a mistake, or this PC cannot run it
    // One that binds waits for his yes: nothing is given yet.
    std::optional<mods::WindowOrder> waits{};
    std::string question{};
    // The way back: the game before the first one and behind the last one.
    std::optional<UndoHistory::Point> before{};
    std::shared_ptr<const save::SaveFile> after{};
    bool can_go_back = false;
    WindowKeys keys{};  // of the facts that `waits` was named by
};

// Whether a mod may give orders at all at this moment: its windows may be open, and nothing of a turn waits.
[[nodiscard]] bool mod_orders_open(const Session& session);
// He has pressed a button of the script. Does nothing when he has not allowed it.
[[nodiscard]] ModOrders press_mod_button(Session& session, std::size_t script, const mods::WindowPress& press);
// His yes to the order that waits. Nothing is given when the game is another one since.
[[nodiscard]] ModOrders give_agreed_order(Session& session, ModOrders asked);
// The map is open at the start of his turn: the next script whose turn is not settled yet acts, or is settled without
// acting. Nothing = every one is settled. Asked until then, each time when the note of the one before is closed.
[[nodiscard]] std::optional<ModOrders> next_orders_of_turn(Session& session);
// The same for the screen: when a mod works longer than a moment, the sign of a long turn comes (#2121), and what is
// pressed meanwhile is not done.
[[nodiscard]] std::optional<ModOrders> next_orders_with_sign(Session& session);
// Takes all of them back in one step, also with the comfort "undo" off. False when something has happened since.
bool take_mod_orders_back(Session& session, const ModOrders& orders);
// A line in the message log: the orders of a mod went back, by the note or by the key of the undo.
void log_orders_taken_back(Session& session);

}  // namespace openmoo2::app
