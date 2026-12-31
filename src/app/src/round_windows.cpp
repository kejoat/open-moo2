// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The windows the program opens by itself in a round of the main loop (round_windows.hpp).
#include "openmoo2/app/round_windows.hpp"

#include <cstddef>
#include <functional>
#include <utility>

#include "fleet_handlers.hpp"
#include "net_room_flow.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/file_notices.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/app/own_sounds.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/texts_notice.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {
namespace {

// Whether a box of the program may open now: not during a fade or a film, and not where others would wait for the click
// that closes it. Over the console of the computer that decides it may: nobody_clicks() takes its words from there.
bool box_may_open(const Session& session, ui::ScreenStack& screens) {
    if (screens.empty() || screens.fading() || ui::is_film(screens.top()->name())) {
        return false;
    }
    return !screens.top()->waits_for_others() ||
           (session.guests && dynamic_cast<const ui::HandOverScreen*>(screens.top()) != nullptr);
}

// A box with what `words` returns, in the codes of the fonts; it is asked only when a box may open. True: it is open.
bool say(Session& session, ui::ScreenStack& screens, const std::function<std::string()>& words) {
    if (!box_may_open(session, screens)) {
        return false;
    }
    const std::string text = words();
    if (text.empty()) {
        return false;
    }
    auto box = note_box(session, text);
    if (!box.next) {
        return false;
    }
    screens.push(std::move(box.next));
    return true;
}

}  // namespace

void windows_of_the_round(Session& session, ui::ScreenStack& screens, ProgramWords& words) {
    look_after_net_game(session, &screens);  // a turn that is calculated looks after the lines itself
    if (session.guests) {                    // a menu or box at the computer that decides stops nobody
        screens.go_on_covered();
        room_gives_way(session, screens);
    }
    // A file of the game data was missing for a turn, an order or a window: the player is told (#541).
    show_data_notice(session, screens);
    if (!session.tables_limited.empty()) {
        (void)say(session, screens, [&] {
            return render::utf8_to_font_text(
                limited_numbers_text(std::exchange(session.tables_limited, {}), session.language));
        });
    }
    // The rules of a loaded game are not those it was played with (#936).
    if (!session.rules_notice[0].empty()) {
        (void)say(session, screens, [&] {
            return render::utf8_to_font_text(
                std::exchange(session.rules_notice, {}).at(static_cast<std::size_t>(session.language)));
        });
    }
    // Colonists for whom a colony of the loaded game had no place are gone (#1183).
    if (!session.surplus_gone.empty()) {
        (void)say(session, screens, [&] { return surplus_text(session); });
    }
    if (box_may_open(session, screens)) {
        show_settings_notice(session, screens, words.settings);
    }
    if (!words.lost_folder.empty()) {
        (void)say(session, screens, [&] { return render::utf8_to_font_text(std::exchange(words.lost_folder, {})); });
    }
    if (const auto refused = take_refused_picture()) {
        session.file_notices.add(refused->places ? FileNotice::Kind::places_refused : FileNotice::Kind::picture_refused,
                                 refused->file, refused->fault);
    }
    if (const auto refused = take_refused_sound()) {
        session.file_notices.add_sound(refused->file, refused->fault);
    }
    if (!words.files || box_may_open(session, screens)) {
        show_file_notice(session, screens, words.files);
    }
    if (!words.texts_changed.empty() &&
        say(session, screens, [&] { return render::utf8_to_font_text(std::exchange(words.texts_changed, {})); }) &&
        words.texts_told) {
        words.texts_told();
    }
    // The notice about older English texts waits for the start videos.
    if (!words.texts_notice_dir.empty()) {
        std::filesystem::path dir;
        const auto text = [&] {
            dir = std::exchange(words.texts_notice_dir, {});
            const auto due = game_start_texts_notice(dir, true, session.files->language(), session.language);
            return due ? render::utf8_to_font_text(*due) : std::string{};
        };
        if (say(session, screens, text)) {
            (void)content::take_classic_texts_warning(dir, content::UiLanguage::en,
                                                      DataLanguage::english);  // shown: never again
        }
    }
    nobody_clicks(session, screens);  // behind everything that may have opened a window
}

}  // namespace openmoo2::app
