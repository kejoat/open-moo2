// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The pages of the settings in the running program (#540, docs/design/menus.md): puts the rows of the window, the
// program and the rules beside those of ui/settings_rows.hpp, says what cannot be changed now, and opens a page. Remake
// only: Classic has the original's own settings page (game_menu.hpp).
//
// To open a page from any screen or menu: `session.settings_page(ui::SettingsPage::sound)` gives the transition; the
// page closes back to where it was opened. In Classic, and without game data, it is unset or stays.
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/display_rows.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/own_pointers.hpp"
#include "openmoo2/app/own_sounds.hpp"
#include "openmoo2/app/picture_row.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/pointer_film.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/settings_pages.hpp"
#include "openmoo2/ui/settings_screen.hpp"

namespace openmoo2::app {

// What the pages need of the program; it must outlive every page. Unset functions = tests.
struct SettingsHost {
    platform::DisplayControl* display = nullptr;
    std::function<platform::MonitorState()> monitor_state{};
    std::function<bool()> look_given{};         // --monitor-look still decides over the look of an old monitor
    std::function<ComfortSettings()> values{};  // as they are in the file
    ui::SettingsHandler changed{};
    // Remembers everything as a page opens; what it returns brings it back (SettingsKeeper::remember). Unset = Cancel
    // hands the old values to `changed`.
    std::function<std::function<void()>()> remember{};
    ui::SettingsScreen::Released released{};  // the rows "Default" has put back
    // Settings whose default stands in the file by the player's hand; asked when a page opens.
    std::function<std::vector<std::string>()> typed_defaults{};
    bool start_is_set = false;  // the command line decides over every start
    DisplayRows::Chosen display_chosen{};
    PictureRow* picture = nullptr;  // the row "Picture size"; one page is open at a time, so they share it
    // Settings of the program that are no ComfortSettings, and whether the command line has said something else.
    struct ProgramSwitch {
        std::function<bool()> get{};
        std::function<void(bool)> set{};
        bool named = false;
    };
    ProgramSwitch vsync{};
    // The mouse pointer (#2426): the number of a PointerStyle.
    struct PointerRow {
        std::function<int()> get{};
        std::function<void(int)> set{};
        bool named = false;
        std::function<std::string(std::size_t race)> race_name{};  // UTF-8; unset or empty = a number
        std::function<render::PointerFilmPtr(int)> picture{};      // the normal pointer of a choice
        std::function<std::optional<ui::Bilingual>()> note{};      // about the choice of the moment
    };
    PointerRow pointer{};
    std::function<std::vector<std::string>()> sound_devices{};  // their names, asked at every picture of a page
    std::function<int()> sound_channels{};                      // of the device in use; unset = two
    std::function<bool()> sound_rooms{};  // whether echoes of rooms work here; unset = nothing is played, all rows
    ui::SettingsScreen::ActionHandler other{};  // "import", "replay"
    std::function<render::Size()> canvas{};     // the canvas a battle gets now, for the tiles of its panel
    // Nothing but the galaxy map lies under the settings: only there the rules of a running game can be changed
    // (running_rules.hpp).
    std::function<bool()> over_map{};
    // A new game is being set up under the settings: only then the mods read for it count (#158).
    std::function<bool()> setting_up{};
    // For the list of own files (own_files_list.hpp): a new look whose finds the game takes over at once, so that the
    // list shows what counts. Unset = nothing was looked at; the pointers are then read for the list alone.
    std::function<FoundSounds()> look_at_sounds{};
    std::function<OwnPointers()> look_at_pointers{};
    std::function<render::Size()> scene_window{};  // the shape a scene gets; empty = without Widescreen
};
// By the windows of a new game, or by the room in which people at other computers gather for one: that one takes the
// place of the windows.
[[nodiscard]] bool sets_up_new_game(const ui::ScreenStack& stack, const Session& session);

// Every row a page can have: ui::settings_rows(), the window's, the program's and the rules'.
[[nodiscard]] std::vector<ui::SettingRow> all_setting_rows(const Session& session, const SettingsHost& host,
                                                           DisplayRows* display);
// The settings after a change on a page. Its copy may be older than what the program itself has written down since the
// page was opened, in values no page has a row for: those of `stored` stay. Cancel goes the same way with the values of
// the moment the page was opened (SettingsKeeper).
[[nodiscard]] ComfortSettings settings_of_page(const ComfortSettings& page, const ComfortSettings& stored);
// Why a row cannot be changed now; empty = it can. `over_map` as in SettingsHost.
[[nodiscard]] std::optional<ui::Bilingual> setting_lock(const Session& session, const ui::SettingRow& row,
                                                        bool over_map = true);

// What the program has to say about a row in place of its explanation; empty = nothing.
[[nodiscard]] std::optional<ui::Bilingual> note_on(const ui::SettingRow& row, const SettingsHost& host,
                                                   const DisplayRows* display);
// Why a row is dimmed by another setting of `values`: the picture size without Widescreen, the fades with "No fades".
[[nodiscard]] std::optional<ui::Bilingual> lock_by_setting(const ComfortSettings& values, const ui::SettingRow& row);

// The languages the open game data have their texts in.
struct TextLanguages {
    DataLanguage automatic = DataLanguage::english;  // what the automatic choice finds
    std::vector<DataLanguage> has{};
    // The one a choice means; a language the data do not have counts as automatic.
    [[nodiscard]] DataLanguage of(DataLanguage chosen) const;
};
[[nodiscard]] TextLanguages text_languages(const Session& session);
// The natural names (#1051) are dimmed while the chosen texts have none (#3052).
[[nodiscard]] std::optional<ui::Bilingual> names_lock(const TextLanguages& texts, const ComfortSettings& values,
                                                      const ui::SettingRow& row);

// Makes the pages known to the program: Session::settings_page and the game menu's way to them. Classic gets neither:
// it has the original's own page. `session` and `host` must outlive every screen.
void install_settings_pages(Session& session, const SettingsHost& host, GameMenuHost& menu, bool classic);

// The page over whatever is open. Errors name the missing data.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_settings_page(Session& session,
                                                                                    const SettingsHost& host,
                                                                                    ui::SettingsPage page);
// A dialog that leads to the six pages: what F10 opens as long as the menus have no buttons for them (#538, #539).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_settings_menu(Session& session);

// The rules window of the page Gameplay: the rules of the next new game, or those of the running game, where the open
// ones can be changed (#1094) or all can only be read. `kept` is told of accepted ones for the next game, `kept_own` of
// the player's own sets when they were changed. `galaxy` opens the Galaxy window of the same choice first (#1691).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_rules_of_settings(
    Session& session, ui::RulesPage page, std::function<void(const std::vector<std::string>&)> kept,
    bool over_map = true, std::function<void(const OwnRuleSets&)> kept_own = {}, bool galaxy = false);

}  // namespace openmoo2::app
