// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows of mods in a running game (mod_windows.hpp).
#include "mod_windows.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <utility>

#include "campaign_script.hpp"
#include "game_inputs.hpp"
#include "mod_order_windows.hpp"
#include "mod_orders.hpp"
#include "mod_panels.hpp"
#include "mod_scripts.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace {

constexpr std::uint8_t kRelationGone = 7;  // in the answers of game.relation; 0 to 6 are the treaties of the record
constexpr std::uint8_t kWarOfAll = 6;

std::string_view code_of(Language language) {
    return language == Language::german ? "de" : "en";
}

std::string own(const Session& session, std::string_view en, std::string_view de) {
    return std::string{session.language == Language::german ? de : en};
}

// The empires of his list of races: those he has met, those who are gone, whom everybody knows by name also without
// having met them, and for one who sees all the others, too. One without a name in the copy is left out.
std::vector<mods::WindowFacts::Empire> empires_of(const Session& session, const save::SaveFile& copy,
                                                  const sim::RacesView& view, WindowKeys* keys) {
    std::vector<mods::WindowFacts::Empire> out;
    for (const sim::RaceRow& row : view.rows) {
        if (row.empire >= copy.players.size()) {
            continue;
        }
        mods::WindowFacts::Empire one{.name = data_name(session, shown_race(session, copy.players[row.empire]))};
        if (one.name.empty()) {
            continue;
        }
        if (row.eliminated) {
            one.relation = kRelationGone;
        } else if (row.contact) {  // without it the record has zeros, and those are no answer
            one.relation = std::min(row.treaty, kWarOfAll);
            one.trade = row.trade ? std::int64_t{row.trade_bc} : std::int64_t{0};
            one.research = row.research ? std::int64_t{row.research_rp} : std::int64_t{0};
            one.spies = std::int64_t{row.spies};
        }
        out.push_back(std::move(one));
        if (keys != nullptr) {
            keys->empires.push_back(static_cast<std::uint8_t>(row.empire));
        }
    }
    return out;
}

// The entry of a script in the pages that are kept; a game that was loaded anew begins with none.
ModPages::One& page_of(Session& session, const mods::GameScript& script) {
    if (!session.mod_pages) {
        session.mod_pages = std::make_shared<ModPages>();
    }
    const std::string mark = mods::script_mark(*script.mod);
    std::vector<ModPages::One>& all = session.mod_pages->all;
    const auto at = std::ranges::find(all, mark, &ModPages::One::mark);
    return at != all.end() ? *at : all.emplace_back(ModPages::One{.mark = mark});
}

// Whether its text was run and has no function for a page: then it has panels only.
bool has_no_page(const Session& session, const mods::GameScript& script) {
    return session.mod_pages && std::ranges::any_of(session.mod_pages->all, [&script](const ModPages::One& p) {
               return p.silent && p.mark == mods::script_mark(*script.mod);
           });
}

ui::ModPagePart drawn(const mods::WindowPart& part) {
    using From = mods::WindowPart::Kind;
    using To = ui::ModPagePart::Kind;
    ui::ModPagePart out{.kind = part.kind == From::heading ? To::heading
                                : part.kind == From::text  ? To::text
                                : part.kind == From::table ? To::table
                                : part.kind == From::bar   ? To::bar
                                                           : To::button,
                        .text = part.text,
                        .columns = part.columns,
                        .value = part.value,
                        .most = part.most,
                        .button = part.button,
                        .number = part.number};
    for (const std::vector<mods::WindowPart::Cell>& row : part.rows) {
        std::vector<ui::ModPagePart::Cell>& cells = out.rows.emplace_back();
        for (const mods::WindowPart::Cell& cell : row) {
            cells.push_back({.text = cell.text, .number = cell.number});
        }
    }
    return out;
}

// In place of a page whose window.lua has a fault.
std::string fault_words(const Session& session, const std::string& title) {
    return session.language == Language::german
               ? std::format(
                     "In der Seite des Mods {} ist ein Fehler. Sie bleibt aus, bis du das Spiel "
                     "neu lädst. Das Spiel und das Skript des Mods laufen weiter. Der Autor "
                     "findet die Stelle in der Logdatei des Programms.",
                     title)
               : std::format(
                     "There is a mistake in the page of the mod {}. It stays off until you load "
                     "the game again. The game and the script of the mod go on. The author finds "
                     "the place in the log file of the program.",
                     title);
}

ui::Transition notice(Session& session, const std::string& error) {
    return cannot_open(session, error);
}

}  // namespace

// ---- the seam ----

Expected<mods::WindowFacts, std::string> window_facts(const Session& session, std::optional<std::uint16_t> colony,
                                                      WindowKeys* keys) {
    const auto rules = play_rules(session);
    if (!session.save || !rules) {
        return Unexpected<std::string>{"no game is running"};
    }
    const auto person = static_cast<sim::PlayerId>(session.viewer);
    const sim::ViewOptions view = session_view_options(session);
    // From here on only the copy: `session.save` is not looked at again.
    auto copy = save::copy_for(*session.save, person, view, session.journal);
    if (!copy) {
        return Unexpected<std::string>{copy.error().message};
    }
    auto state = save::to_turn_state(*copy, "<copy>");
    auto colonies = save::to_colonies_list_view(*copy, person, rules->economy, "<copy>", view);
    const auto races = save::to_races_view(*copy, person, rules->economy, rules->research, rules->diplomacy,
                                           rules->espionage, "<copy>");
    if (!state || !colonies || !races) {
        return Unexpected<std::string>{!state      ? state.error().message
                                       : !colonies ? colonies.error().message
                                                   : races.error().message};
    }
    mods::WindowFacts out;
    out.turn = std::max<std::int64_t>(sim::mission_turn(*state), 0) + 1;
    out.person = static_cast<std::uint8_t>(person);
    out.own_name = data_name(session, shown_race(session, *copy, static_cast<int>(person)));
    out.units = units_of(session);
    out.now = sim::turn_numbers(*state, static_cast<int>(person));
    out.treasury = colonies->empire.reserve;
    for (const sim::ColoniesListRow& row : colonies->rows) {
        if (row.colony == colony) {
            out.colony_on_screen = out.colonies.size() + 1;
        }
        out.colonies.push_back({.name = data_name(session, row.planet_name),
                                .population = row.population,
                                .most_population = row.max_population,
                                .production = row.industry,
                                .food = row.food,
                                .research = row.science,
                                .income = row.bc});
    }
    out.empires = empires_of(session, *copy, *races, keys);
    if (session.records && person < session.records->size()) {  // his own turns alone
        out.turns = session.records->at(person).turns;
    }
    if (keys != nullptr) {
        out.orders = order_facts(session,
                                 {.copy = std::make_shared<const save::SaveFile>(std::move(*copy)),
                                  .state = std::make_shared<sim::TurnState>(std::move(*state)),
                                  .colonies = std::make_shared<const sim::ColoniesListView>(std::move(*colonies)),
                                  .rules = rules,
                                  .person = person,
                                  .view = view},
                                 *keys);
    }
    return out;
}

// ---- the pages ----

bool window_failed(const Session& session, const mods::GameScript& script) {
    return session.mod_pages && std::ranges::any_of(session.mod_pages->all, [&script](const ModPages::One& p) {
               return p.fault && p.mark == mods::script_mark(*script.mod);
           });
}

void note_window_fault(Session& session, const mods::GameScript& script, const mods::FilledWindow& window) {
    OPENMOO2_LOG_ERROR("app", "the windows of the mod {} are off until the game is loaded again: {}: {}",
                       log::untrusted(script.mod->head.id), scripting::to_string(window.fault), window.detail);
    ModPages::One& kept = page_of(session, script);
    kept = {.mark = std::move(kept.mark), .fault = true};
}

std::vector<ui::ModPagePart> drawn_parts(std::span<const mods::WindowPart> parts) {
    std::vector<ui::ModPagePart> out;
    for (const mods::WindowPart& part : parts) {
        out.push_back(drawn(part));
    }
    return out;
}

bool mod_windows_open(const Session& session) {
    return session.in_game && session.program_is_remake() && !session.campaign && session.save && session.mod_scripts &&
           !session.turn && !played_by_seats(session) && !mod_question_waits(session);
}

bool has_mod_page(const Session& session, std::size_t script) {
    if (!mod_windows_open(session) || script >= session.mod_scripts->size()) {
        return false;
    }
    const mods::GameScript& one = (*session.mod_scripts)[script];
    return one.runs() && !one.mod->window.empty() && !window_failed(session, one) && !has_no_page(session, one);
}

ui::ModPage mod_page(Session& session, std::size_t script) {
    ui::ModPage out;
    if (!has_mod_page(session, script)) {
        out.instead = own(session, "This page cannot be opened now.", "Diese Seite lässt sich jetzt nicht öffnen.");
        // An open page with a fault, asked for again in another language.
        if (mod_windows_open(session) && script < session.mod_scripts->size()) {
            const mods::GameScript& off = (*session.mod_scripts)[script];
            if (off.runs() && window_failed(session, off)) {
                const std::string title = quoted_mod_title(*off.mod, session.language);
                out.whose = "Mod " + title;
                out.instead = fault_words(session, title);
            }
        }
        return out;
    }
    const mods::GameScript& one = (*session.mod_scripts)[script];
    const std::string title = quoted_mod_title(*one.mod, session.language);
    out.whose = "Mod " + title;
    ModPages::One& kept = page_of(session, one);
    const bool current = kept.filled && kept.game.lock() == session.save &&
                         kept.scripts.lock() == session.mod_scripts && kept.viewer == session.viewer &&
                         kept.language == session.language && kept.scouts == session.scouts;
    const auto when = [&session](std::int64_t turn) {
        return std::format("{} {}", session.language == Language::german ? "Spielzug" : "Turn", turn);
    };
    out.when = when(kept.turn);
    if (!current) {       // what is kept costs nothing when it is opened again
        WindowKeys keys;  // not used: a page only names what it shows
        const auto facts = window_facts(session, {}, one.mod->wants_orders() ? &keys : nullptr);
        if (!facts) {
            OPENMOO2_LOG_ERROR("app", "no page of a mod: {}", facts.error());
            out.when.clear();
            out.instead = own(session, "This page cannot be opened now.", "Diese Seite lässt sich jetzt nicht öffnen.");
            return out;
        }
        out.when = when(facts->turn);
        ++session.mod_pages->runs;
        mods::FilledWindow filled = mods::fill_window(*one.mod, one.shown, *facts, code_of(session.language));
        if (filled.fault == scripting::Fault::machine) {
            OPENMOO2_LOG_ERROR("app", "no page of a mod, this PC cannot run its script: {}", filled.detail);
            out.instead = own(session, "This PC cannot show the page just now. Close other programs and open it again.",
                              "Dieser PC kann die Seite gerade nicht zeigen. Schließe andere Programme und öffne sie "
                              "noch einmal.");
            return out;
        }
        if (filled.fault != scripting::Fault::none) {
            note_window_fault(session, one, filled);
            out.instead = fault_words(session, title);
            return out;
        }
        kept = {.mark = std::move(kept.mark),
                .game = session.save,
                .scripts = session.mod_scripts,
                .viewer = session.viewer,
                .language = session.language,
                .scouts = session.scouts,
                .turn = facts->turn,
                .parts = std::move(filled.parts),
                .filled = true};
        kept.silent = !filled.listens;
    }
    out.parts = drawn_parts(kept.parts);
    out.may_press = may_order(session, *one.mod, OrderSwitch::press);
    if (kept.silent) {
        out.instead =
            own(session, "This mod has no page of its own. Its panels are switched on in the list of the mods.",
                "Dieser Mod hat keine eigene Seite. Seine Tafeln schaltest du in der Liste der Mods ein.");
    } else if (out.parts.empty()) {
        out.instead = own(session, "The mod shows nothing at the moment.", "Der Mod zeigt im Moment nichts.");
    }
    return out;
}

// ---- the windows ----

namespace {

// What a page was filled for.
struct Seen {
    std::shared_ptr<const save::SaveFile> game{};
    std::shared_ptr<const std::vector<mods::GameScript>> scripts{};
    std::string allowed{};
    std::vector<Scout> scouts{};
    friend bool operator==(const Seen&, const Seen&) = default;
};

ui::Transition open_page(Session& session, std::size_t script, bool over_list) {
    if (!session.assets) {
        return ui::Transition::stay();
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        return notice(session, art.error());
    }
    // From the list its button goes back there, else the list takes the place of the page: the script can be ended
    // there, and then its page must not come back.
    std::function<ui::Transition()> scripts;
    if (!over_list) {
        scripts = [&session] {
            ui::Transition to = open_game_scripts(session);
            if (dynamic_cast<const ui::GameScriptsScreen*>(to.next.get()) != nullptr) {  // and not a notice
                to.kind = ui::Transition::Kind::replace;
            }
            return to;
        };
    }
    auto page = std::make_unique<ui::ModPageScreen>(std::move(*art), mod_page(session, script), session.language,
                                                    std::move(scripts));
    page->set_page_source([&session, script] { return mod_page(session, script); });
    // The page is filled again when orders, the undo or the two switches have changed something since.
    const auto now = [&session] {
        return Seen{.game = session.save,
                    .scripts = session.mod_scripts,
                    .allowed = session.options.mod_orders,
                    .scouts = session.scouts};
    };
    page->set_hooks(
        {.press = [&session, script](const std::string& button,
                                     std::int64_t number) { return press_in_window(session, script, button, number); },
         .again = [&session, script, now, seen = now()]() mutable -> std::optional<ui::ModPage> {
             if (Seen is = now(); is != seen) {
                 seen = std::move(is);
                 return mod_page(session, script);
             }
             return std::nullopt;
         }});
    return ui::Transition::push(std::move(page));
}

}  // namespace

std::string end_script_question(const Session& session, const mods::GameScript& script) {
    const std::string title = quoted_mod_title(*script.mod, session.language);
    return session.language == Language::german
               ? std::format(
                     "Das Skript des Mods {} in diesem Spiel beenden? Was es geändert hat, bleibt. Es läuft in "
                     "diesem Spiel nicht mehr an. Ein älterer Spielstand hat es noch.",
                     title)
               : std::format(
                     "End the script of the mod {} in this game? What it has changed stays. It will not run "
                     "again in this game. An older save of it still has it.",
                     title);
}

void end_mod_script(Session& session, std::size_t script) {
    if (!mod_windows_open(session) || script >= session.mod_scripts->size() || !(*session.mod_scripts)[script].runs()) {
        return;
    }
    auto without = std::make_shared<mods::GameScripts>(*session.mod_scripts);
    (*without)[script].end = mods::ScriptEnd::declined;
    OPENMOO2_LOG_INFO("app", "the player ends the script of the mod {} in this game",
                      log::untrusted((*without)[script].mod->head.id));
    session.mod_scripts = std::move(without);
}

std::vector<ui::GameScriptRow> game_script_rows(const Session& session) {
    std::vector<ui::GameScriptRow> out;
    if (!session.mod_scripts) {
        return out;
    }
    const auto words = [&session](std::string_view en, std::string_view de) { return own(session, en, de); };
    for (std::size_t i = 0; i < session.mod_scripts->size(); ++i) {
        const mods::GameScript& s = (*session.mod_scripts)[i];
        ui::GameScriptRow row{.title = quoted_mod_title(*s.mod, session.language),
                              .page = has_mod_page(session, i),
                              .runs = s.runs() && mod_windows_open(session)};
        const bool faulty_page = s.runs() && !s.mod->window.empty() && window_failed(session, s);
        for (std::size_t p = 0; row.runs && !s.mod->window.empty() && p < row.panels.size(); ++p) {
            row.panels[p] = s.mod->panels[p] ? std::optional{panel_switched_on(session, *s.mod, p)} : std::nullopt;
        }
        for (std::size_t w = 0; row.runs && w < row.orders.size(); ++w) {
            row.orders[w] = s.mod->orders[w] ? std::optional{may_order(session, *s.mod, static_cast<OrderSwitch>(w))}
                                             : std::nullopt;
        }
        row.state = row.page   ? words("runs, has a page", "läuft, hat eine Seite")
                    : row.runs ? words("runs", "läuft")
                               : words("ended", "beendet");
        switch (s.end) {
            case mods::ScriptEnd::none:
                row.about = words("The script of this mod runs at the end of every turn.",
                                  "Das Skript dieses Mods läuft am Ende jedes Spielzugs.");
                row.about += faulty_page ? words(
                                               " There is a mistake in its windows: they stay off until you load the "
                                               "game again.",
                                               " In seinen Fenstern ist ein Fehler: Sie bleiben aus, bis du das Spiel "
                                               "neu lädst.")
                             : row.page ? words(" Its page shows you what it has to say.",
                                                " Auf seiner Seite steht, was es dir zeigen will.")
                                        : std::string{};
                break;
            case mods::ScriptEnd::fault:
                row.about = words("The script was stopped because of a mistake in it. This game goes on without it.",
                                  "Das Skript wurde wegen eines Fehlers angehalten. Dieses Spiel geht ohne es weiter.");
                break;
            case mods::ScriptEnd::other_program:
                row.about = words(
                    "The script could not go on with this version of the program. This game goes on "
                    "without it.",
                    "Das Skript konnte mit dieser Version des Programms nicht weiterlaufen. Dieses Spiel "
                    "geht ohne es weiter.");
                break;
            case mods::ScriptEnd::declined:
                row.about =
                    words("You have ended this script or not allowed it. This game goes on without it.",
                          "Du hast dieses Skript beendet oder nicht erlaubt. Dieses Spiel geht ohne es weiter.");
                break;
        }
        out.push_back(std::move(row));
    }
    return out;
}

ui::Transition open_game_scripts(Session& session) {
    if (!session.assets) {
        return ui::Transition::stay();
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        return notice(session, art.error());
    }
    ui::GameScriptsScreen::Actions actions;
    actions.rows = [&session] { return game_script_rows(session); };
    actions.open = [&session](std::size_t script) { return open_page(session, script, true); };
    actions.end = [&session](std::size_t script) -> ui::Transition {
        if (!session.mod_scripts || script >= session.mod_scripts->size()) {
            return ui::Transition::stay();
        }
        // No mark is noted with the yes: it ends the script in this game and allows nothing.
        auto question = ask_for_marks(session, end_script_question(session, (*session.mod_scripts)[script]), {},
                                      [&session, script](bool yes) {
                                          if (yes) {
                                              end_mod_script(session, script);
                                          }
                                          return ui::Transition::stay();
                                      });
        return question ? std::move(*question) : notice(session, question.error());
    };
    actions.panel = [&session](std::size_t script, std::size_t screen) {
        if (session.mod_scripts && script < session.mod_scripts->size()) {
            const mods::Mod& mod = *(*session.mod_scripts)[script].mod;
            switch_panel(session, mod, screen, !panel_switched_on(session, mod, screen));
        }
    };
    actions.orders = [&session](std::size_t script, std::size_t which) {
        return press_order_switch(session, script, static_cast<OrderSwitch>(which));
    };
    if (session.open_mods) {
        actions.mods = [&session] { return session.open_mods(); };
    }
    return ui::Transition::push(
        std::make_unique<ui::GameScriptsScreen>(std::move(*art), session.language, std::move(actions)));
}

bool has_mod_windows(const Session& session) {
    return mod_windows_open(session) && !session.mod_scripts->empty() &&
           !(session.window_comes && session.window_comes());
}

ui::Transition open_mod_windows(Session& session) {
    if (!has_mod_windows(session)) {
        return ui::Transition::stay();
    }
    std::vector<std::size_t> pages;
    for (std::size_t i = 0; i < session.mod_scripts->size(); ++i) {
        if (has_mod_page(session, i)) {
            pages.push_back(i);
        }
    }
    return pages.size() == 1 ? open_page(session, pages.front(), false) : open_game_scripts(session);
}

}  // namespace openmoo2::app
