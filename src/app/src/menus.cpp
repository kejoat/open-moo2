// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/menus.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/options_screen.hpp"

namespace openmoo2::app {

std::optional<Language> menu_language(const Session& session) {
    return session.program_mode.value_or(session.game_mode) == save::SidecarMode::modern
               ? std::optional{session.language}
               : std::nullopt;
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_options_screen(Session& session) {
    const auto language = menu_language(session);
    if (!language) {
        return Unexpected<std::string>{"options screen: only in the Remake"};
    }
    if (!session.assets) {
        return Unexpected<std::string>{"options screen: no data folder is open"};
    }
    auto art = ui::load_options_screen_art(*session.assets, *language);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto screen = std::make_unique<ui::OptionsScreen>(
        std::move(*art), [&session](ui::MenuWord page) { return open_menu_page(session, page); },
        [&session](ui::MenuWord word) { return explain_menu_word(session, word); });
    screen->set_art_source([&session]() -> std::shared_ptr<const ui::OptionsScreenArt> {
        auto again = ui::load_options_screen_art(*session.assets, session.language);
        return again ? std::move(*again) : nullptr;
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

ui::Transition open_menu_page(Session& session, ui::MenuWord page) {
    if (page == ui::MenuWord::mods) {
        return session.open_mods ? session.open_mods() : ui::Transition::stay();
    }
    const auto to = ui::menu_page(page);
    OPENMOO2_LOG_DEBUG("app", "menus: page {}", ui::menu_word(page).en);
    return to && session.settings_page ? session.settings_page(*to) : ui::Transition::stay();
}

ui::Transition explain_menu_word(Session& session, ui::MenuWord word) {
    const ui::Bilingual about = ui::menu_word_about(word);
    if (about.en.empty() || !session.assets) {
        return ui::Transition::stay();
    }
    auto metal = ui::load_metal_art(*session.assets);
    if (!metal) {
        OPENMOO2_LOG_WARN("app", "menus: no help box: {}", metal.error());
        return ui::Transition::stay();
    }
    return ui::Transition::push(
        std::make_unique<ui::HelpBoxScreen>((*metal)->help, std::string{ui::menu_word_title(word).in(session.language)},
                                            std::string{about.in(session.language)}));
}

namespace {

// The menus with the buttons of the settings, and a page of the settings.
constexpr std::array<std::string_view, 3> kSettingsWindows{"options", "game-menu", "settings"};

bool is_settings_window(std::string_view name) noexcept {
    return std::ranges::find(kSettingsWindows, name) != kSettingsWindows.end();
}

}  // namespace

bool is_menu_of_settings(const ui::Screen& screen) noexcept {
    return is_settings_window(screen.name()) && screen.name() != "settings";
}

bool settings_may_open(ui::ScreenStack& stack) {
    if (stack.fading() || stack.empty() || std::ranges::any_of(stack.names(), is_settings_window)) {
        return false;
    }
    const std::string_view top = stack.top()->name();
    return top != "help-box" && !ui::is_film(top);  // F10 ends a film, as every key
}

bool only_map_open(const ui::ScreenStack& stack) {
    // What was open before the game began is none of its screens. Everything unknown over the map counts as open.
    const std::vector<std::string_view> names = stack.names();
    const auto lowest = std::ranges::find_if(names, ui::is_main_screen);
    return lowest != names.end() && *lowest == "galaxy-map" &&
           std::ranges::all_of(lowest + 1, names.end(), is_settings_window);
}

ui::Transition open_menu_of_settings(Session& session, const ui::Screen& top) {
    if (!menu_language(session)) {
        return ui::Transition::stay();
    }
    if (session.in_game && session.game_menu) {
        ui::Transition menu = session.game_menu();
        if (auto* screen = dynamic_cast<ui::GameMenuScreen*>(menu.next.get());
            screen != nullptr && screen->has_pages()) {
            screen->set_only_pages(top.name() != "galaxy-map");
            return menu;
        }
    }
    auto screen = open_options_screen(session);
    if (!screen) {
        OPENMOO2_LOG_WARN("app", "{}", screen.error());
        return ui::Transition::stay();
    }
    return ui::Transition::push(std::move(*screen));
}

std::string menu_tooltip(const ui::Screen& top, render::Point at, Language language) {
    std::optional<ui::MenuWord> word;
    if (const auto* menu = dynamic_cast<const ui::MainMenuScreen*>(&top)) {
        word = menu->word_at(at);
    } else if (const auto* game = dynamic_cast<const ui::GameMenuScreen*>(&top)) {
        word = game->word_at(at);
    } else if (const auto* options = dynamic_cast<const ui::OptionsScreen*>(&top)) {
        word = options->word_at(at);
    }
    return word ? std::string{ui::menu_word_about(*word).in(language)} : std::string{};
}

}  // namespace openmoo2::app
