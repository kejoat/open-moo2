// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/game_menu.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include <vector>

#include "campaign_runs.hpp"
#include "load_saved.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/deleted_saves.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/load_page.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/save_page.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "save_look.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

// H strings of the game menu (docs/re/game-menu.md "Texts").
constexpr std::size_t kHNoFile = 0xB2;
constexpr std::size_t kHDamaged = 0xB3;
constexpr std::size_t kHNetworkGame = 0xB4;
constexpr std::size_t kHNotLoaded = 0xB8;
constexpr std::size_t kHNewGame = 0xBA;
constexpr std::size_t kHLeave = 0xBB;
constexpr std::size_t kHFirstMonth = 0xBE;
constexpr std::size_t kHStardate = 0xCA;
constexpr std::size_t kHUnnamed = 0xCB;
constexpr std::size_t kHSaveLast = 0xCC;
constexpr std::size_t kHLoadLast = 0xCD;
constexpr std::size_t kHNoneForSeveral = 0xF4;
constexpr std::size_t kHNotForSeveral = 0xFD;
constexpr std::size_t kHEmptySlot = 0x184;
constexpr std::string_view kDamagedMark = "* INVALID *";  // both lines of such a slot

// A string of the data's H table; "" when missing.
std::string h_text(const Session& session, std::size_t number) {
    if (session.assets) {
        if (auto h = session.assets->h_strings()) {
            if (auto s = (*h)->at(number)) {
                return std::string{*s};
            }
        }
    }
    return {};
}

std::string h_text(const Session& session, std::size_t number, int value) {
    return format_game_text(h_text(session, number), std::array<FormatArg, 1>{static_cast<std::int32_t>(value)});
}

std::string own_text(const Session& session, std::string_view english, std::string_view german) {
    return render::utf8_to_font_text(session.language == Language::german ? german : english);
}

// The plain notice and yes/no boxes of the menu.
ui::Transition notice(Session& session, std::string text) {
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "notice box: {}", !art ? art.error() : fonts.error());
        return ui::Transition::stay();
    }
    return ui::Transition::push(
        std::make_unique<ui::NoticeBoxScreen>(*art, *fonts, std::move(text), ui::kNoticeTextBaseMap));
}

// Null when its pictures are missing.
// `no`: what happens then, unset = the box closes. `enter`: whether ENTER is a YES. `weighs`: the YES throws away the
// running game, so ENTER alone says no in the Remake (ConfirmBoxScreen::set_weighs).
std::unique_ptr<ui::Screen> question_box(Session& session, std::string text, std::function<ui::Transition()> yes,
                                         std::function<ui::Transition()> no = {}, bool enter = true,
                                         bool weighs = false) {
    auto art = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "question box: {}", !art ? art.error() : fonts.error());
        return nullptr;
    }
    auto box = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, std::move(text), nullptr,
                                                      ui::box_text_base(ui::kQuestionKindBase, 0));
    box->set_beside_game();
    box->set_enter_counts(enter);
    if (weighs) {
        box->set_weighs();
    }
    box->set_follow_up([yes = std::move(yes), no = std::move(no)](bool ok) {
        return ok ? yes() : no ? no() : ui::Transition::pop();
    });
    return box;
}

ui::Transition question(Session& session, std::string text, const std::function<ui::Transition()>& yes,
                        const std::function<ui::Transition()>& no = {}) {
    auto box = question_box(session, std::move(text), yes, no);
    return box ? ui::Transition::push(std::move(box)) : yes();  // without the box the player gets what was asked for
}

// question() after a save that failed: YES loses what was played, or changed in the campaign editor, since the last one
// (#2341).
ui::Transition losing_question(Session& session, std::string text, const std::function<ui::Transition()>& yes,
                               const std::function<ui::Transition()>& no = {}) {
    auto box = question_box(session, std::move(text), yes, no, true, true);
    return box ? ui::Transition::push(std::move(box)) : yes();
}

// "The game could not be saved. ... Leave anyway?" (#1084)
std::string leave_words(const Session& session) {
    return std::format("{} {}", render::utf8_to_font_text(auto_not_saved_text(session)),
                       own_text(session, "Leave anyway?", "Trotzdem beenden?"));
}

// Whether the menu behaves as the original's: the program's mode decides, not that of the save (rule 0, #1522).
bool as_the_original(const Session& session) {
    return session.program_is_classic();
}

// The same before a new game (#1522).
std::string new_game_words(const Session& session) {
    return std::format("{} {}", render::utf8_to_font_text(auto_not_saved_text(session)),
                       own_text(session, "Start a new game anyway?", "Trotzdem ein neues Spiel beginnen?"));
}

// A whole game that needs a mod or rule set this program does not have (#936). Classic keeps the original's mark.
bool needs_rules(const Session& session, const SaveSlot& slot) {
    return !slot.needs[0].empty() && session.program_is_remake();
}

}  // namespace

void cut_to_row(const Session& session, std::string& name) {
    const auto fonts = session.assets ? session.assets->fonts() : Unexpected<std::string>{std::string{"no data"}};
    constexpr std::size_t kNameFont = 2;  // of the list
    render::TextStyle style;
    style.font = kNameFont;
    while (fonts && !name.empty() && render::text_width(**fonts, style, name) > ui::kSaveNameWidth) {
        name.pop_back();
    }
}

ui::SaveRow save_row(const Session& session, const SaveSlot& slot) {
    ui::SaveRow row;
    // The original's words count the slot; a file that stands in none has 0 (#2241).
    const auto name = [&] {
        return !slot.name.empty() ? slot.name
               : slot.number > 0  ? h_text(session, kHUnnamed, slot.number)
                                  : own_text(session, "Saved game without a name", "Spielstand ohne Namen");
    };
    if (slot.state == SlotState::empty) {
        return row;
    }
    if (slot.state == SlotState::damaged) {
        row.state = ui::SaveRow::State::damaged;
        row.name = kDamagedMark;
        row.stardate = kDamagedMark;
        if (needs_rules(session, slot)) {
            row.name = name();
            row.stardate = own_text(session, "needs other rules", "braucht andere Regeln");
        }
    } else {
        row.state = slot.state == SlotState::network ? ui::SaveRow::State::network : ui::SaveRow::State::ready;
        row.name = name();
        // A point in every language: the original's own list writes it so, unlike its map (seen with German data,
        // #873).
        row.stardate = std::format("{}{}.{}", h_text(session, kHStardate),
                                   (std::int64_t{slot.stardate_x10} + slot.date_shift) / 10,
                                   (std::int64_t{slot.stardate_x10} + slot.date_shift) % 10);
        if (slot.mods && session.program_is_remake()) {
            row.stardate += ", Mods";
        }
        row.icon = std::min<std::uint8_t>(slot.game_mode, 2);
    }
    if (slot.time && slot.time->month >= 1 && slot.time->month <= 12) {
        const std::string month = h_text(session, kHFirstMonth + static_cast<std::size_t>(slot.time->month) - 1);
        row.date = std::format("{:>3} {:2}, {:<4}  {:02}:{:02}", month, slot.time->day, slot.time->year,
                               slot.time->hour, slot.time->minute);
    }
    return row;
}

namespace {

std::string list_label(const Session& session, SaveListKind kind) {
    switch (kind) {
        case SaveListKind::own:
            return own_text(session, "my saves", "eigene");
        case SaveListKind::own_second:
            return own_text(session, "older files", "ältere");
        case SaveListKind::others:
            return own_text(session, "quick, auto", "weitere");
        case SaveListKind::kept:
            break;  // the Remake's (load_page.cpp)
        case SaveListKind::original:
            return own_text(session, "original", "Original");
    }
    return {};
}

// The message for a slot that cannot be loaded. `art`: with the original's box, null = one of the Remake's.
ui::Transition not_loadable(Session& session, const std::shared_ptr<const ui::GameMenuArt>& art, const SaveSlot& slot) {
    if (slot.newer) {  // only a Remake save, so the original has no words for it
        OPENMOO2_LOG_WARN("app", "save slot {}: {}", slot.number, slot.problem);
        return notice(session, render::utf8_to_font_text(newer_save_text(session, slot.file)));
    }
    if (slot.state == SlotState::network && session.program_is_remake()) {
        return notice(session, own_text(session,
                                        "This game was played over a network. All its players can go on at this "
                                        "computer: load it in the main menu under MULTIPLAYER, HOTSEAT.",
                                        "Dieses Spiel lief über ein Netzwerk. Alle können an diesem Computer "
                                        "weiterspielen: Lade es im Hauptmenü unter MEHRSPIELER, HOTSEAT."));
    }
    if (needs_rules(session, slot)) {
        OPENMOO2_LOG_WARN("app", "save slot {}: {}", slot.number, slot.problem);
        return notice(session, render::utf8_to_font_text(slot.needs.at(static_cast<std::size_t>(session.language))));
    }
    const std::size_t number = slot.state == SlotState::empty     ? kHNoFile
                               : slot.state == SlotState::network ? kHNetworkGame
                                                                  : kHDamaged;
    std::string text = h_text(session, number, slot.number);
    if (session.program_is_remake()) {
        // The original's text names its own file; here the file may have another name.
        const std::string file = content::to_utf8(
            (slot.file.empty() ? game_save_path(session, {}, std::format("SAVE{}", slot.number)) : slot.file)
                .filename());
        const std::string original = std::format("SAVE{}.GAM", slot.number);
        if (const std::size_t at = text.find(original); at != std::string::npos) {
            text.replace(at, original.size(), render::utf8_to_font_text(file));
        }
    }
    if (slot.state == SlotState::damaged) {
        OPENMOO2_LOG_WARN("app", "save slot {}: {}", slot.number, slot.problem);
        if (session.program_is_remake()) {
            const std::string why = render::utf8_to_font_text(unreadable_save_text(session, slot));
            const bool whole = slot.trouble == SaveTrouble::held || slot.trouble == SaveTrouble::too_long;
            return notice(session, whole ? why : std::format("{} {}", text, why));
        }
    }
    if (!art) {
        return notice(session, std::move(text));
    }
    return ui::Transition::push(
        std::make_unique<ui::WarningBoxScreen>(art->warning, art->fonts, std::move(text), art->made_for));
}

// Keeps the last used slot in the settings.
void remember_slot(Session& session, int number) {
    if (session.options.last_slot == number) {
        return;
    }
    session.options.last_slot = number;
    if (session.remember_options) {
        session.remember_options(session.options);
    }
}

// The same before another save is loaded (#1605). When slot 10 itself is to be loaded, the second place failed.
std::string load_words(const Session& session, const fs::path& next) {
    const fs::path& dir = !session.auto_save_dir.empty() ? session.auto_save_dir : session.save_dir;
    const bool ten = same_file(next, game_save_path(session, dir, std::format("SAVE{}", kAutoSaveSlot)));
    const std::string why = ten ? file_not_saved_text(session, game_save_path(session, dir, kClosedSaveName))
                                : auto_not_saved_text(session);
    return std::format("{} {}", render::utf8_to_font_text(why), own_text(session, "Load anyway?", "Trotzdem laden?"));
}

// Writes the auto-save of a game that is left by a button of the menu. The error text; empty also when there was
// nothing to save. `next`: the save that is loaded then; it stays as it is.
std::string save_the_game_left(const Options& options, Session& session, const fs::path& next = {}) {
    if (!session.in_game || session.door || campaign_forbids_saving(session) ||  // `door`: the other computer has it
        (run_by_machine(options) && session.save_dir.empty() && session.auto_save_dir.empty())) {
        return {};
    }
    if (nothing_played(session)) {
        OPENMOO2_LOG_INFO("app", "leaving: nothing was played since {} was loaded, nothing is written",
                          log::path_str(session.own_files->loaded_from));
        return {};
    }
    session.own_files->waited_for.clear();  // here a moment of waiting is worth it again
    std::string err = write_auto_save(session, next);
    if (err.empty()) {
        if (next.empty()) {  // else the slot that is loaded is the one used last
            remember_slot(session, kAutoSaveSlot);
        }
    } else {
        OPENMOO2_LOG_WARN("app", "leaving the game: {}", err);
    }
    return err;
}

// Loads a slot; a failure is a notice. `several`: from the list for several people.
ui::Transition load_slot(const Options& options, Session& session, const SaveSlot& slot, bool own,
                         bool several = false) {
    OPENMOO2_LOG_DEBUG("app", "game menu: load slot {}", slot.number);
    auto game = load_game(options, session, slot.file, several);
    if (!game) {
        OPENMOO2_LOG_WARN("app", "save slot {}: {}", slot.number, game.error());
        const std::string what = slot.number == 0  // no slot, so the original has no words for it
                                     ? own_text(session, "This game could not be loaded", "Laden nicht möglich")
                                     : h_text(session, kHNotLoaded, slot.number);
        return notice(session, std::format("{}. {}", what, render::utf8_to_font_text(game.error())));
    }
    if (own) {
        remember_slot(session, slot.number);
    }
    if (session.program_is_remake()) {
        session.own_files->declined = seen_by_loading(session, slot.file);
    }
    return std::move(*game).transition();
}

// The notice after a save that failed; in the Remake the question whether to write over a game that cannot be kept.
// `after`: what follows when he has said yes and it worked.
ui::Transition not_saved(Session& session, int number, const std::string& name, const std::string& err,
                         const std::function<ui::Transition()>& after) {
    OPENMOO2_LOG_WARN("app", "save slot {}: {}", number, err);
    if (const std::string text = kept_question(session, number); !text.empty()) {
        // ENTER does not count: he has just pressed it behind the name of his save.
        if (auto box = question_box(
                session, render::utf8_to_font_text(text),
                [&session, number, name, after] {
                    const std::string again = save_to_slot(session, number, name, true);
                    return again.empty()
                               ? after()
                               : notice(session, render::utf8_to_font_text(slot_not_saved_text(session, number)));
                },
                {}, false)) {
            return ui::Transition::push(std::move(box));
        }
    }
    return notice(session, render::utf8_to_font_text(slot_not_saved_text(session, number)));
}

// Whether "Continue" of the Remake says that this file cannot be read just now (#1114). In Classic the button is dark.
bool told_to_wait(const Session& session, const SaveSlot& slot) {
    return slot.state == SlotState::damaged && slot.trouble == SaveTrouble::held && session.program_is_remake();
}

}  // namespace

ui::Transition save_notice(Session& session, std::string text) {
    return session.assets ? notice(session, std::move(text)) : ui::Transition::stay();
}

ui::Transition save_failed(Session& session, int number, const std::string& name, const std::string& err,
                           const std::function<ui::Transition()>& after) {
    return not_saved(session, number, name, err, after);
}

ui::Transition open_saved_game(const Options& options, Session& session, const std::filesystem::path& file) {
    return into_game(load_slot(options, session, read_save_slot(file, 0), false));
}

ui::Transition into_game(ui::Transition t) {
    const bool game = t.kind != ui::Transition::Kind::push && t.kind != ui::Transition::Kind::stay;
    // The choice of the next player stands there at once (recorded, docs/re/hotseat.md "Fades and sounds").
    const bool map = !t.next || t.next->name() != "next-player";
    return game ? std::move(t).fading(true, map) : std::move(t);
}

ui::Transition load_chosen(const Options& options, Session& session, const SaveSlot& chosen, bool own, bool several) {
    const SaveSlot slot = look_again(chosen, names_shown(session));
    if (slot.state != SlotState::ready && !(several && slot.state == SlotState::network)) {
        return not_loadable(session, nullptr, slot);
    }
    if (several && slot.game_mode == 0) {
        return notice(session, own_text(session, "This is a game for one player. LOAD GAME in the main menu opens it.",
                                        "Das ist ein Spiel für eine Person. SPIEL LADEN im Hauptmenü öffnet es."));
    }
    const auto load = [&options, &session, slot, own, several] {
        return load_slot(options, session, slot, own, several);
    };
    if (session.in_game && campaign_forbids_saving(session)) {  // another game ends this one for good: asked first
        return question(session, campaign_leave_text(session, false), load);
    }
    // From the menu of a running game: that one is saved first (#1605).
    if (session.in_game && !save_the_game_left(options, session, slot.file).empty()) {
        return losing_question(session, load_words(session, slot.file), load);
    }
    return load();
}

namespace {

// What the load list of Classic can do; the save page adds to it.
ui::GameMenuActions load_actions(const Options& options, Session& session,
                                 const std::shared_ptr<const ui::GameMenuArt>& art) {
    // The lists as they were drawn: a click means the file the player saw.
    auto shown = std::make_shared<std::vector<SaveList>>();
    ui::GameMenuActions actions;
    actions.lists = [&session, shown] {
        *shown = list_saves(session);
        std::vector<ui::SaveRows> rows;
        for (const SaveList& list : *shown) {
            ui::SaveRows& out = rows.emplace_back();
            out.label = list_label(session, list.kind);
            for (std::size_t i = 0; i < out.rows.size(); ++i) {
                out.rows[i] = save_row(session, list.slots[i]);
            }
        }
        return rows;
    };
    actions.last_slot = [&session] { return session.options.last_slot; };
    actions.load = [&options, &session, shown](std::size_t list, std::size_t row) {
        const SaveList& l = (*shown)[list];
        // As in the original the game that is left is lost.
        return load_slot(options, session, l.slots[row], l.kind == SaveListKind::own);
    };
    actions.not_loadable = [&session, shown, art, load = actions.load](std::size_t list, std::size_t row) {
        SaveSlot& slot = (*shown)[list].slots[row];
        slot = look_again(std::move(slot), names_shown(session));
        return slot.state == SlotState::ready ? load(list, row) : not_loadable(session, art, slot);
    };
    return actions;
}

// "New game": the options screen over a fresh main menu.
ui::Transition start_again(const Options& options, Session& session) {
    auto choices = open_new_game_options(options, session);
    if (!choices) {
        return notice(session, render::utf8_to_font_text(choices.error()));
    }
    auto menu = open_main_menu(options, session);  // what the options screen goes back to
    if (!menu) {
        return notice(session, render::utf8_to_font_text(menu.error()));
    }
    // Of the game that is left, also one that may be saved: its guide would speak on the next game's screens (#2274).
    session.campaign.reset();
    return ui::Transition::restart(std::move(*menu), std::move(*choices)).fading(true, false);
}

}  // namespace

ui::Transition quit_program(Session& session) {
    const std::string lost = save_open_editor(session);
    return lost.empty() || !session.assets
               ? ui::Transition::quit()
               : losing_question(session, render::utf8_to_font_text(lost), [] { return ui::Transition::quit(); });
}

// Quit: writes the auto-save first and asks when that fails.
ui::Transition leave_program(const Options& options, Session& session) {
    OPENMOO2_LOG_DEBUG("app", "leave the program: in game={}", session.in_game);
    // An editor behind this game may have something unsaved, too.
    return leave_saved(options, session, [&session] { return quit_program(session); });
}

ui::Transition leave_saved(const Options& options, Session& session, const std::function<ui::Transition()>& then,
                           const std::function<ui::Transition()>& stay) {
    return save_the_game_left(options, session).empty() || !session.assets
               ? then()
               : losing_question(session, leave_words(session), then, stay);
}

namespace {

// The running game when the window is closed: slot 10, the second place, then the question.
std::unique_ptr<ui::Screen> close_running_game(const Options& options, Session& session, bool may_ask,
                                               std::shared_ptr<void> standing) {
    // A campaign that allows no saving (#620) loses nothing the player did not know: no second place and no question.
    if (!session.in_game || session.door || campaign_forbids_saving(session)) {
        return nullptr;
    }
    if (nothing_played(session)) {  // as in leave_program
        OPENMOO2_LOG_INFO("app", "the window is closed: nothing was played since {} was loaded, nothing is written",
                          log::path_str(session.own_files->loaded_from));
        return nullptr;
    }
    session.own_files->waited_for.clear();
    const std::string err = write_closing_save(session);
    if (err.empty()) {
        return nullptr;
    }
    const bool asks = may_ask && !run_by_machine(options) && session.assets != nullptr;
    OPENMOO2_LOG_ERROR("app", "the game could not be saved while the window was closed: {}; the player is asked: {}",
                       err, asks);
    return asks ? question_box(
                      session, leave_words(session),
                      [standing = std::move(standing)] { return ui::Transition::quit(); }, {}, true, true)
                : nullptr;
}

}  // namespace

// The X of the window: what the campaign editor has not saved yet comes first, also behind its test and behind a game
// that was loaded from there (#1638); the game is saved in any case.
std::unique_ptr<ui::Screen> close_program(const Options& options, Session& session, bool may_ask,
                                          std::shared_ptr<void> standing) {
    if (const std::string lost = save_open_editor(session); !lost.empty()) {
        const bool asks = may_ask && !run_by_machine(options) && session.assets != nullptr;
        OPENMOO2_LOG_ERROR(
            "app", "the campaign editor is not saved while the window is closed; the player is asked: {}", asks);
        if (asks) {
            auto box = question_box(
                session, render::utf8_to_font_text(lost),
                [&options, &session, standing] {
                    auto next = close_running_game(options, session, true, standing);
                    return next ? ui::Transition::push(std::move(next)) : ui::Transition::quit();
                },
                {}, true, true);
            if (box) {
                return box;
            }
        }
    }
    return close_running_game(options, session, may_ask, std::move(standing));
}

// The GAME menu: load, save, new game, quit, options and volumes.
Expected<std::unique_ptr<ui::Screen>, std::string> open_game_menu(const Options& options, Session& session,
                                                                  GameMenuHost host) {
    if (!session.assets || !session.save) {
        return Unexpected<std::string>{"game menu: no game is running"};
    }
    const auto language = menu_language(session);
    auto art = ui::load_game_menu_art(*session.assets, false, language);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    ui::GameMenuActions actions = load_actions(options, session, *art);
    auto saved_later = std::make_shared<bool>(false);  // over the question of not_saved: the menu closes after it
    actions.save = [&session, saved_later](std::size_t row, const std::string& name) -> std::optional<ui::Transition> {
        OPENMOO2_LOG_DEBUG("app", "game menu: save to slot {}", row + 1);
        const int number = static_cast<int>(row) + 1;
        const std::string err = save_to_slot(session, number, name);
        return err.empty() ? std::nullopt : std::optional{not_saved(session, number, name, err, [saved_later] {
            *saved_later = true;
            return ui::Transition::pop();
        })};
    };
    actions.saved_later = [saved_later] { return std::exchange(*saved_later, false); };
    actions.new_game = [&options, &session] {
        const bool for_good = campaign_forbids_saving(session);
        // The original asks whether to give the game up; the Remake keeps it.
        return question(
            session,
            for_good                   ? campaign_leave_text(session, false)
            : session.door             ? own_text(session, "Leave this network game and start a new one?",
                                                  "Dieses Netzwerkspiel verlassen und ein neues beginnen?")
            : as_the_original(session) ? h_text(session, kHNewGame)
                                       : own_text(session, "Save this game and start a new one?",
                                                  "Dieses Spiel speichern und ein neues beginnen?"),
            [&options, &session, for_good] {
                if (!for_good && !as_the_original(session) && !save_the_game_left(options, session).empty()) {
                    // The Remake saves as QUIT does; the original loses the game here (#1522).
                    return losing_question(session, new_game_words(session),
                                           [&options, &session] { return start_again(options, session); });
                }
                return start_again(options, session);
            });
    };
    actions.quit = [&options, &session] {
        // A campaign that keeps nothing ends in the main menu (S78).
        if (campaign_forbids_saving(session) && session.main_menu) {
            return question(session, campaign_leave_text(session),
                            [&session] { return leave_running_campaign(session); });
        }
        return question(session, h_text(session, kHLeave),
                        [&options, &session] { return leave_program(options, session); });
    };
    actions.no_save = [&session] {
        return notice(session, render::utf8_to_font_text(session.door ? saved_elsewhere_text(session)
                                                                      : campaign_saving_text(session)));
    };
    actions.options = [&session](const GameOptions& values) {
        const int last_slot = session.options.last_slot;  // the menu's copy may be older
        const LastNewGame new_game = session.options.new_game;
        std::string declined = std::move(session.options.declined_states);
        std::string folder = std::move(session.options.load_folder);
        std::string scripts = std::move(session.options.allowed_scripts);
        std::string panels = std::move(session.options.mod_panels);
        std::string orders = std::move(session.options.mod_orders);
        session.options = values;
        session.options.last_slot = last_slot;
        session.options.new_game = new_game;
        session.options.declined_states = std::move(declined);
        session.options.load_folder = std::move(folder);
        session.options.allowed_scripts = std::move(scripts);
        session.options.mod_panels = std::move(panels);
        session.options.mod_orders = std::move(orders);
        if (session.remember_options) {
            session.remember_options(session.options);
        }
    };
    actions.levels = std::move(host.volumes);
    actions.volume = std::move(host.set_volume);
    actions.keep_volumes = std::move(host.keep_volumes);
    ui::GameMenuState start;
    start.save_shut = campaign_forbids_saving(session) || session.door != nullptr;
    start.options = session.options;
    start.fresh_names = session.program_is_remake();
    if (host.remake_settings) {
        start.more_settings = own_text(session, "Remake settings", "Remake-Einstellungen");
        actions.more_settings = std::move(host.remake_settings);
    }
    if (language) {
        actions.load_page = [&options, &session] {
            auto page = open_load_page(options, session, false, false);
            return page ? ui::Transition::push(std::move(*page))
                        : notice(session, render::utf8_to_font_text(page.error()));
        };
        actions.save_page = [&session, saved_later] {
            auto page = open_save_page(session, [saved_later] { *saved_later = true; });
            return page ? ui::Transition::push(std::move(*page))
                        : notice(session, render::utf8_to_font_text(page.error()));
        };
        actions.page = [&session](ui::MenuWord page, bool over_map) { return open_menu_page(session, page, over_map); };
        actions.explain = [&session](ui::MenuWord word) { return explain_menu_word(session, word); };
    }
    auto menu = std::make_unique<ui::GameMenuScreen>(std::move(*art), std::move(start), std::move(actions));
    if (language) {
        menu->set_art_source([&session]() -> std::shared_ptr<const ui::GameMenuArt> {
            auto again = ui::load_game_menu_art(*session.assets, false, session.language);
            return again ? std::move(*again) : nullptr;
        });
    }
    return std::unique_ptr<ui::Screen>{std::move(menu)};
}

// Alt + F9 and Alt + F10 on the map.
ui::Transition ask_about_last_slot(const Options& options, Session& session, bool load) {
    const int number = session.options.last_slot;
    OPENMOO2_LOG_DEBUG("app", "map key: {} the slot used last, {}", load ? "load" : "save", number);
    // Classic's alone; a slot behind the ten was used in the Remake (#2975).
    if (!session.assets || !session.save || number < 1 || number > kSaveSlots) {
        return ui::Transition::stay();
    }
    const SaveSlot slot = own_slots(session).slots[static_cast<std::size_t>(number) - 1];
    // Here the original calls a file it cannot read an empty slot, too, and a save into it gets these words as its
    // name.
    const bool readable = slot.state == SlotState::ready || slot.state == SlotState::network;
    std::string name = readable ? save_row(session, slot).name : h_text(session, kHEmptySlot);
    // The original counts from 0 here, although its lists count from 1.
    std::string text = format_game_text(h_text(session, load ? kHLoadLast : kHSaveLast),
                                        std::array<FormatArg, 2>{number - 1, std::string_view{name}});
    if (!load) {
        return question(session, std::move(text), [&session, number, name = std::move(name)] {
            const std::string err = save_to_slot(session, number, name);
            return err.empty() ? ui::Transition::pop()
                               : not_saved(session, number, name, err, [] { return ui::Transition::pop(); });
        });
    }
    return question(session, std::move(text), [&options, &session, slot] {
        if (slot.state == SlotState::ready) {
            return into_game(load_slot(options, session, slot, true));
        }
        auto art = ui::load_game_menu_art(*session.assets, false, menu_language(session));
        return art ? not_loadable(session, *art, slot) : ui::Transition::pop();
    });
}

// The load list of the main menu.
Expected<std::unique_ptr<ui::Screen>, std::string> open_load_list(const Options& options, Session& session,
                                                                  bool several) {
    if (!session.assets) {
        return Unexpected<std::string>{"load list: the data is not open"};
    }
    if (session.program_is_remake()) {
        return open_load_page(options, session, several, true);
    }
    auto art = ui::load_game_menu_art(*session.assets, true);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    ui::GameMenuActions actions = load_actions(options, session, *art);
    for (auto* action : {&actions.load, &actions.not_loadable}) {  // the second one loads, too: look_again
        *action = [act = std::move(*action)](std::size_t list, std::size_t row) { return into_game(act(list, row)); };
    }
    return std::unique_ptr<ui::Screen>{
        std::make_unique<ui::GameMenuScreen>(std::move(*art), ui::GameMenuState{}, std::move(actions))};
}

namespace {

// A slot the original offers in its list for several: any game that is not for one.
bool for_several(const SaveSlot& slot) {
    return (slot.state == SlotState::ready || slot.state == SlotState::network) && slot.game_mode >= 1 &&
           slot.game_mode <= 3;
}

}  // namespace

std::string no_multiplayer_save(const Session& session) {
    return std::ranges::any_of(own_slots(session).slots, for_several) ? std::string{}
                                                                      : h_text(session, kHNoneForSeveral);
}

MultiplayerListFixes multiplayer_list_fixes(const std::optional<std::vector<std::string>>& chosen) {
    const auto has = [&](std::string_view id) { return chosen && std::ranges::find(*chosen, id) != chosen->end(); };
    return {.month = has("fix.ui.load_list_month"), .slot_number = has("fix.ui.load_slot_number")};
}

int refused_slot_number(const MultiplayerListFixes& fixes, std::size_t row) noexcept {
    return static_cast<int>(row) + (fixes.slot_number ? 1 : 0);
}

std::string multiplayer_list_date(const MultiplayerListFixes& fixes, std::string_view month, int day, int year,
                                  int hour, int minute) {
    // The original leaves the month's place empty; with the fix the line is that of the main menu's list.
    return std::format("{:>3} {:2}, {:<4}  {:02}:{:02}", fixes.month ? month : std::string_view{}, day, year, hour,
                       minute);
}

// The original's list of the set-up, with its faults (no month in the dates, a refused slot named one too low) unless
// the bug-fix menu mends them.
Expected<std::unique_ptr<ui::Screen>, std::string> open_multiplayer_load_list(const Options& options,
                                                                              Session& session) {
    if (!session.assets) {
        return Unexpected<std::string>{"saves for several: the data is not open"};
    }
    auto art = ui::load_multiplayer_load_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto warning = ui::load_warning_box_art(*session.assets, ui::multiplayer_load_palette((*art)->base));
    if (!warning) {
        return Unexpected<std::string>{warning.error()};
    }
    const auto slots = std::make_shared<std::array<SaveSlot, kSaveSlots>>(own_slots(session).slots);
    // Before the first new Classic game nothing is chosen: the original's list.
    const MultiplayerListFixes fixes = multiplayer_list_fixes(
        session.last_rules_classic ? std::optional{remembered_rules(session, sim::RuleMode::classic)} : std::nullopt);
    OPENMOO2_LOG_DEBUG("app", "saves for several: fixes month={} slot number={}", fixes.month, fixes.slot_number);
    ui::MultiplayerLoadScreen::Rows rows;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const SaveSlot& slot = (*slots)[i];
        const ui::SaveRow line = save_row(session, slot);
        const bool empty = slot.state == SlotState::empty;
        rows[i] = {.loadable = for_several(slot),
                   .icon = line.icon,
                   .name = empty ? h_text(session, kHEmptySlot) : line.name,
                   .stardate = empty ? std::string{kDamagedMark} : line.stardate};
        if (!empty && slot.time) {
            const int month = slot.time->month;
            const std::string name = month >= 1 && month <= 12
                                         ? h_text(session, kHFirstMonth + static_cast<std::size_t>(month) - 1)
                                         : std::string{};
            rows[i].date =
                multiplayer_list_date(fixes, name, slot.time->day, slot.time->year, slot.time->hour, slot.time->minute);
        }
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::MultiplayerLoadScreen>(
        std::move(*art), std::move(rows),
        [&options, &session, slots, fixes, fonts = (*art)->base.fonts,
         warning = *warning](std::size_t row) -> ui::Transition {
            const SaveSlot& slot = (*slots)[row];
            if (!for_several(slot)) {
                return ui::Transition::push(std::make_unique<ui::WarningBoxScreen>(
                    warning, fonts, h_text(session, kHNotForSeveral, refused_slot_number(fixes, row)), std::nullopt));
            }
            return into_game(load_slot(options, session, slot, true, true));
        },
        [] { return ui::Transition::pop().fading(true, true); })};
}

// The question about what is newer than slot 10 or CLOSED, or than `picked`, the save he has said YES to; without the
// further states. `answers`: what he has said since he clicked.
static ContinueStep look_for_newer(const Session& session, std::string answers, const std::filesystem::path& picked) {
    using Ask = ContinueStep::Ask;
    undo_half_deletions(session.save_dir);
    ContinueGame base = continue_slot(session, auto_save_slot(session));
    ContinueStep out{.own = base.slot.file, .picked = !picked.empty(), .answers = std::move(answers)};
    if (session.save_dir.empty() || session.program_is_classic()) {
        out.opens = std::move(base.slot);
        return out;  // the original continues with slot 10 alone
    }
    if (out.picked) {
        base = {.slot = read_save_slot(picked, kAutoSaveSlot, names_shown(session))};
    } else if (base.slot.state == SlotState::damaged && !told_to_wait(session, base.slot)) {
        // Slot 10 is damaged and there is no CLOSED: whatever can be loaded is offered.
        base.instead_of = std::exchange(base.slot, {});
    }
    out.opens = std::move(base.slot);
    NewerStates newer = newer_states(session, out.opens.file, out.answers);
    const auto older = [](const std::filesystem::path& a, const std::filesystem::path& b) {
        return written_order(written_at(a), written_at(b)) < 0;
    };
    // Slot 10 is held and may be newer than what could be offered: that is told first, for a YES would end at it
    // (#2076).
    if (told_to_wait(session, out.opens) && (!newer.newest || !older(out.opens.file, newer.newest->state.file))) {
        out.ask = Ask::held;
        out.other = out.opens;
        return out;
    }
    std::optional<SaveSlot> unreadable;
    if (base.instead_of && (!newer.newest || !older(base.instead_of->file, newer.newest->state.file))) {
        unreadable = std::move(base.instead_of);
    }
    if (!newer.unreadable.empty() && (!unreadable || newer.held || older(unreadable->file, newer.unreadable))) {
        unreadable = read_save_slot(newer.unreadable, kAutoSaveSlot, names_shown(session));
    }
    if (unreadable) {
        out.ask = told_to_wait(session, *unreadable) ? Ask::held : Ask::damaged;
        out.other = std::move(*unreadable);
        out.left = out.opens.file;
        if (out.ask == Ask::damaged && newer.newest) {  // the question names the newest one that can be loaded
            out.opens = read_save_slot(newer.newest->state.file, kAutoSaveSlot, names_shown(session));
        }
        if (out.ask == Ask::damaged && out.opens.state != SlotState::ready) {
            out.ask = Ask::nothing;
        }
    } else if (newer.newest) {
        out.ask = Ask::newer;
        out.newer = std::move(newer.newest);
    }
    return out;
}

// The same with the further states. Not after a YES: they are surely older, and the next Continue asks. `held`: what
// another program had for itself meanwhile.
static ContinueStep look_for_step(const Session& session, std::string answers, const std::filesystem::path& picked,
                                  const HeldLooks& held) {
    using Ask = ContinueStep::Ask;
    ContinueStep out = look_for_newer(session, std::move(answers), picked);
    if (out.ask == ContinueStep::Ask::nothing && out.opens.state == SlotState::ready && !out.picked) {
        out.further = further_state(session, out.opens.file, out.answers);
        if (out.further && session.program_is_remake()) {
            out.ask = Ask::further;
        }
    }
    // It was read, and then held when it was compared with the others: that says nothing about any of them (#2904).
    if (out.opens.state == SlotState::ready && out.ask != Ask::held && held.has(out.opens.file) &&
        session.program_is_remake()) {
        out.other = out.opens;
        out.other.state = SlotState::damaged;
        out.other.trouble = SaveTrouble::held;
        out.other.problem = std::format("{} is held by another program", log::path_str(out.opens.file));
        out.ask = Ask::held;
        out.newer.reset();
        out.further.reset();
    }
    return out;
}

// The step a click leads to.
template <class Look>
static ContinueStep step_of_click(const Session& session, const Look& look) {
    if (session.program_is_classic()) {  // the original waits for nothing
        const HeldLooks held;
        return look(held);
    }
    ClickWait until;
    ContinueStep out = look_patiently(until, look);
    out.until = until;
    if (out.ask == ContinueStep::Ask::held) {
        HeldLooks::told(out.other.file);
    }
    return out;
}

ContinueStep first_step(const Session& session) {
    return step_of_click(session, [&](const HeldLooks& held) { return look_for_step(session, {}, {}, held); });
}

// next_step() of one look at the files.
static ContinueStep step_after(const Session& session, const ContinueStep& before, bool yes, const HeldLooks& held) {
    using Ask = ContinueStep::Ask;
    const std::filesystem::path stays = before.picked ? before.opens.file : std::filesystem::path{};
    if (before.ask == Ask::damaged) {
        std::string answers = add_answers(before.answers, seen_damaged(before.other.file));
        // The question has not named slot 10: when it may be newer the next one does, when it is further the next
        // Continue
        // (#2076). One he has said YES to was named before.
        if (!before.left.empty() && before.left != before.opens.file) {
            answers = add_answers(answers, settled_by(session, before.left, before.picked));
        }
        return look_for_step(session, std::move(answers), before.opens.file, held);
    }
    const std::filesystem::path named = before.newer     ? before.newer->state.file
                                        : before.further ? before.further->file
                                                         : std::filesystem::path{};
    if (named.empty()) {
        return before;
    }
    if (!yes) {
        return look_for_step(session, add_answers(before.answers, no_to(named, before.opens.file)), stays, held);
    }
    // What he leaves for it was named in the question.
    const std::string left = before.opens.file.empty() ? std::string{} : settled_by(session, before.opens.file);
    return look_for_step(session, add_answers(before.answers, left), named, held);
}

ContinueStep next_step(const Session& session, const ContinueStep& before, bool yes) {
    return step_of_click(session, [&](const HeldLooks& held) { return step_after(session, before, yes, held); });
}

// Which of "continue" and "load" the main menu offers.
MainMenuSaves main_menu_saves(const Session& session) {
    using Ask = ContinueStep::Ask;
    const ContinueStep step = look_for_newer(session, {}, {});
    return {.can_continue = step.ask != Ask::nothing || step.opens.state == SlotState::ready ||
                            run_to_continue(session, step).has_value(),
            // The Remake's page leads to every folder of the computer, so there may always be something.
            .can_load = session.program_is_remake() ||
                        std::ranges::any_of(list_saves(session), [](const SaveList& l) { return !l.empty(); })};
}

// Shows the question of a step, or opens the game. A further question takes the place of the box that was answered
// (ConfirmBoxScreen::answer).
static ui::Transition show_step(const Options& options, Session& session, const ContinueStep& step) {
    using Ask = ContinueStep::Ask;
    const auto go_on = [&options, &session, step](bool yes) {
        return [&options, &session, step, yes] { return show_step(options, session, next_step(session, step, yes)); };
    };
    const auto open = [&] {
        if (step.opens.state != SlotState::ready) {
            return ui::Transition::stay();
        }
        ClickWait until = step.until;
        // The map in it has ended and the story went on behind it: nothing of that is told or asked twice (#2103).
        if (const auto run = look_patiently(
                until, [&](const HeldLooks&) { return run_behind(session, step.opens.file, step.answers); })) {
            if (!step.answers.empty()) {
                yes_to_run(session, *run, step);  // he goes on there: what he has said so far counts
            }
            return go_on_with(options, session, *run, until);
        }
        const auto load = [&options, &session, step] {
            ui::Transition game = into_game(load_slot(options, session, step.opens, step.opens.file == step.own));
            // They count when he has played on.
            session.own_files->declined = add_answers(session.own_files->declined, step.answers);
            return game;
        };
        const std::string over =
            look_patiently(until, [&](const HeldLooks&) { return finished_run_question(session, step.opens.file); });
        return over.empty() ? load() : question(session, render::utf8_to_font_text(over), load);
    };
    switch (step.ask) {
        case Ask::nothing:
            if (step.further) {  // Classic asks nothing
                OPENMOO2_LOG_INFO("app", "continue: {} is a further state of the same game",
                                  log::path_str(step.further->file));
            }
            return open();
        case Ask::held:
            OPENMOO2_LOG_WARN("app", "continue: {}", step.other.problem);
            return notice(session, render::utf8_to_font_text(unreadable_save_text(session, step.other)));
        case Ask::damaged:
            OPENMOO2_LOG_WARN("app", "continue: {}; the player is asked about {}", step.other.problem,
                              log::path_str(step.opens.file));
            return question(
                session,
                render::utf8_to_font_text(older_game_question(session, {.slot = step.opens, .instead_of = step.other})),
                go_on(true));
        case Ask::further: {
            OPENMOO2_LOG_INFO("app", "continue: the player is asked about the further state {}",
                              log::path_str(step.further->file));
            auto box = question_box(session, render::utf8_to_font_text(further_state_question(session, *step.further)),
                                    go_on(true), go_on(false));
            return box ? ui::Transition::push(std::move(box)) : open();
        }
        case Ask::newer: {
            OPENMOO2_LOG_INFO("app", "continue: the player is asked about {}, compared with {}",
                              log::path_str(step.newer->state.file),
                              step.opens.file.empty() ? "nothing else" : log::path_str(step.opens.file));
            auto box = question_box(
                session, render::utf8_to_font_text(newer_state_question(session, *step.newer, step.opens.file)),
                go_on(true), go_on(false));
            return box ? ui::Transition::push(std::move(box)) : ui::Transition::stay();
        }
    }
    return ui::Transition::stay();
}

// A story between two maps may be the last thing he has played (#2103). After a wrong clock nobody knows, and he is
// asked; after a NO the next one that may be it comes, then the saves. `tell`: a file of a run that was written last
// and cannot be read is named first.
static ui::Transition go_on_from(const Options& options, Session& session, ContinueStep first, bool tell) {
    const RunsFound runs = runs_found(session, first.until);
    if (const auto run = tell ? unread_run_after(first, runs) : std::nullopt) {
        OPENMOO2_LOG_WARN("app", "continue: {} was written last and cannot be read", log::path_str(run->path));
        std::string text = render::utf8_to_font_text(unread_run_message(session, *run));
        HeldLooks::told(run->path);
        first.until.reset();  // his answer is a new click
        return run->why == UnreadRun::Why::held ? notice(session, std::move(text))
                                                : question(session, std::move(text), [&options, &session, first] {
                                                      return go_on_from(options, session, first, false);
                                                  });
    }
    const auto found =
        look_patiently(first.until, [&](const HeldLooks&) { return run_to_continue(session, first, runs.runs); });
    if (!found) {
        return show_step(options, session, first);
    }
    if (!found->ask) {
        if (!first.answers.empty()) {
            yes_to_run(session, found->run, first);
        }
        return go_on_with(options, session, found->run, first.until);
    }
    const auto yes = [&options, &session, run = found->run, first] {
        yes_to_run(session, run, first);
        return go_on_with(options, session, run);
    };
    const auto no = [&options, &session, run = found->run, first] {
        ContinueStep next = first;
        next.answers = add_answers(next.answers, no_to_run(run));
        next.until.reset();  // a new click
        return go_on_from(options, session, std::move(next), false);
    };
    auto box = question_box(session, render::utf8_to_font_text(run_question(session, found->run)), yes, no);
    return box ? ui::Transition::push(std::move(box)) : go_on_with(options, session, found->run);
}

// The main menu's "continue". In the Remake nothing that may be newer is passed over without a word (#1179, #1853).
ui::Transition continue_game(const Options& options, Session& session) {
    return go_on_from(options, session, first_step(session), true);
}

}  // namespace openmoo2::app
