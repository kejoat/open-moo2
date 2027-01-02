// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows around the orders of a mod (mod_order_windows.hpp).
#include "mod_order_windows.hpp"

#include <format>
#include <memory>
#include <utility>

#include "campaign_script.hpp"
#include "game_inputs.hpp"
#include "mod_scripts.hpp"
#include "mod_windows.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::app {
namespace {

bool german(const Session& session) {
    return session.language == Language::german;
}

// A notice of the program, as about a file: the main loop shows it over the screen.
ui::Transition say(Session& session, std::string_view en, std::string_view de) {
    session.data_notice = render::utf8_to_font_text(german(session) ? de : en);
    return ui::Transition::stay();
}

// How many orders were given and how many were not, in one sentence.
std::string counted(const Session& session, const ModOrders& orders) {
    const bool de = german(session);
    const std::size_t given = orders.given, others = orders.lines.size() - orders.given;
    std::string out = given == 0   ? std::string{de ? "Kein Befehl wurde gegeben." : "No order was given."}
                      : given == 1 ? std::string{de ? "1 Befehl wurde gegeben." : "1 order was given."}
                                   : std::format("{} {}", given, de ? "Befehle wurden gegeben." : "orders were given.");
    if (others > 0) {
        out += others == 1 ? std::string{de ? " 1 war nicht möglich." : " 1 was not possible."}
                           : std::format(" {} {}", others, de ? "waren nicht möglich." : "were not possible.");
    }
    return out;
}

// The note after STOP: what he has switched off, and that the orders stand.
void stop(Session& session, std::size_t script, bool by_itself) {
    if (session.mod_scripts && script < session.mod_scripts->size()) {
        switch_orders(session, *session.mod_scripts->at(script).mod,
                      by_itself ? OrderSwitch::my_turn : OrderSwitch::press, false);
    }
}

// The note as it was when the orders had just been given.
ui::ModOrdersNote first_note(const Session& session, const ModOrders& orders) {
    const bool de = german(session);
    ui::ModOrdersNote out;
    const mods::Mod& mod = *session.mod_scripts->at(orders.script).mod;
    out.whose = "Mod " + quoted_mod_title(mod, session.language);
    const std::int64_t turn = std::int64_t{save::full_stardate(*session.save)} - 35'000 + 1;
    out.when = std::format("{} {}", de ? "Spielzug" : "Turn", turn);
    const OrderSwitch which = orders.by_itself ? OrderSwitch::my_turn : OrderSwitch::press;
    out.can_stop = may_order(session, mod, which);
    if (!orders.instead.empty()) {
        out.words = orders.instead;
        return out;
    }
    out.words = orders.warning + (orders.warning.empty() ? "" : "\n") + counted(session, orders);
    if (orders.by_itself) {
        const bool one = orders.given == 1;
        out.words +=
            de ? std::format(" Der Mod hat {} zu Beginn deines Spielzugs von selbst gegeben.", one ? "ihn" : "sie")
               : std::format(" The mod gave {} by itself at the start of your turn.", one ? "it" : "them");
    }
    if (orders.spent > 0) {
        const std::string money = units_of(session).money;
        out.words +=
            de ? std::format("\nAusgegeben: {} {}. In der Kasse: {} {}.", orders.spent, money, orders.left, money)
               : std::format("\nSpent: {} {}. In store: {} {}.", orders.spent, money, orders.left, money);
        if (orders.by_itself) {
            out.words += de ? " Von selbst kauft er nur, was dich nicht in Schulden bringt."
                            : " By itself it buys only what does not put you into debt.";
        }
    }
    if (orders.given > 0 && !orders.can_go_back) {
        out.words += de ? "\nDas lässt sich nicht zurücknehmen." : "\nThis cannot be taken back.";
    }
    for (const ModOrders::Line& line : orders.lines) {
        out.lines.push_back({.text = line.text, .given = line.given});
    }
    out.can_go_back = orders.can_go_back;
    return out;
}

}  // namespace

ui::ModOrdersNote note_of(const Session& session, const ModOrders& orders, NoteDone done) {
    const bool de = german(session);
    ui::ModOrdersNote out = first_note(session, orders);
    if (done.back == NoteDone::Back::went) {
        out.words = de ? "Alles ist zurückgenommen. Das Spiel ist wieder, wie es vorher war."
                       : "All of it is taken back. The game is as it was before.";
        out.lines.clear();
    } else if (done.back == NoteDone::Back::failed) {
        out.words += de ? "\nDas geht nicht mehr: Das Spiel hat sich inzwischen geändert."
                        : "\nThis cannot be taken back any more: the game has changed since.";
    }
    out.can_go_back = out.can_go_back && done.back == NoteDone::Back::no;
    if (done.stopped) {
        out.words +=
            orders.by_itself
                ? (de ? "\nVon selbst gibt er jetzt keine Befehle mehr." : "\nIt gives no more orders by itself.")
                : (de ? "\nSeine Knöpfe geben jetzt keine Befehle mehr." : "\nIts buttons give no more orders.");
        out.can_stop = false;
    }
    return out;
}

std::optional<ui::Transition> orders_note(Session& session, const ModOrders& orders) {
    if (!session.assets || !session.mod_scripts || orders.script >= session.mod_scripts->size() ||
        (orders.by_itself && orders.given == 0 && orders.instead.empty())) {
        return std::nullopt;
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        return cannot_open(session, art.error());
    }
    // What the two buttons have done so far; lives as long as the note.
    const auto given = std::make_shared<const ModOrders>(orders);
    const auto done = std::make_shared<NoteDone>();
    ui::ModOrdersScreen::Hooks hooks;
    hooks.back = [&session, given, done] {
        done->back = take_mod_orders_back(session, *given) ? NoteDone::Back::went : NoteDone::Back::failed;
        return note_of(session, *given, *done);
    };
    hooks.stop = [&session, given, done] {
        stop(session, given->script, given->by_itself);
        done->stopped = true;
        return note_of(session, *given, *done);
    };
    return ui::Transition::push(std::make_unique<ui::ModOrdersScreen>(std::move(*art), note_of(session, *given),
                                                                      session.language, std::move(hooks)));
}

ui::Transition press_in_window(Session& session, std::size_t script, const std::string& button, std::int64_t number) {
    if (!session.mod_scripts || script >= session.mod_scripts->size()) {
        return ui::Transition::stay();
    }
    const mods::Mod& mod = *session.mod_scripts->at(script).mod;
    if (!mod.orders[0]) {
        return say(session, "The file of this mod does not ask for orders, so this button does nothing.",
                   "Die Datei dieses Mods fragt nicht nach Befehlen, deshalb tut dieser Knopf nichts.");
    }
    if (!may_order(session, mod, OrderSwitch::press)) {
        return say(session,
                   "This mod may not give orders for you. You can allow it in the list \"Mods in this game\": the "
                   "button MODS in the game menu.",
                   "Dieser Mod darf keine Befehle für dich geben. Erlauben kannst du es ihm in der Liste \"Mods in "
                   "diesem Spiel\": der Knopf MODS im Spielmenü.");
    }
    if (!mod_orders_open(session)) {
        return say(session, "A mod can give orders only when all reports of this turn are read and the map is yours.",
                   "Ein Mod kann erst Befehle geben, wenn alle Meldungen dieses Spielzugs gelesen sind und die Karte "
                   "dir gehört.");
    }
    ModOrders orders = press_mod_button(session, script, {.button = button, .number = number});
    if (!orders.waits) {
        auto note = orders_note(session, orders);
        return note ? std::move(*note) : ui::Transition::stay();
    }
    const std::string text = orders.question;
    auto question = ask_for_marks(session, text, {}, [&session, orders = std::move(orders)](bool yes) {
        auto note = yes ? orders_note(session, give_agreed_order(session, orders)) : std::nullopt;
        return note ? std::move(*note) : ui::Transition::stay();  // the note takes the place of the question
    });
    if (!question) {
        return cannot_open(session, question.error());
    }
    if (auto* box = dynamic_cast<ui::ConfirmBoxScreen*>(question->next.get())) {
        box->set_weighs();  // Enter alone is no yes
    }
    return std::move(*question);
}

ui::Transition press_order_switch(Session& session, std::size_t script, OrderSwitch which) {
    if (!session.mod_scripts || script >= session.mod_scripts->size() || !mod_windows_open(session)) {
        return ui::Transition::stay();
    }
    const auto mod = session.mod_scripts->at(script).mod;
    if (may_order(session, *mod, which)) {
        switch_orders(session, *mod, which, false);
        return ui::Transition::stay();
    }
    if (which == OrderSwitch::press) {
        switch_orders(session, *mod, which, true);
        return ui::Transition::stay();
    }
    // A metal box that grows with its words. NO is the first answer: there the keys begin, and closing means NO, too.
    auto art = session.assets ? ui::load_notice_box_art(*session.assets)
                              : Unexpected<std::string>{std::string{"no data is open"}};
    auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no data is open"}};
    if (!art || !fonts) {
        return cannot_open(session, !art ? art.error() : fonts.error());
    }
    const auto words = [](std::string_view text) { return render::utf8_to_font_text(text); };
    const bool de = german(session);
    ui::ChoiceBoxScreen::Hooks hooks;
    hooks.choose = [&session, mod, which](std::size_t answer) {
        if (answer == 1) {
            switch_orders(session, *mod, which, true);
        }
        return ui::Transition::pop();
    };
    hooks.leave = [] { return ui::Transition::pop(); };
    return ui::Transition::push(std::make_unique<ui::ChoiceBoxScreen>(
        std::move(*art), *fonts,
        ui::ChoiceBoxScreen::Words{
            .title = ui::fitting_box_title(**fonts, words(whole_mod_title(*mod, session.language))),
            .text = words(own_turn_question(session)),
            .back = words(de ? "Zurück" : "Back"),
            .next = words(de ? "Weiter" : "Next"),
            .air = 7},
        std::vector<ui::ChoiceOption>{{.text = words(de ? "Nein" : "No")}, {.text = words(de ? "Ja" : "Yes")}},
        std::move(hooks), ui::BoxPlace::screen));
}

}  // namespace openmoo2::app
