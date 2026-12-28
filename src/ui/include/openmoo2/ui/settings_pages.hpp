// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The six pages of the settings (#540, docs/design/menus.md): which rows a page has, in which order and under which
// headings. All of it comes from the one table core/setting_places.hpp.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/settings_rows.hpp"

namespace openmoo2::ui {

// In the order of the menus' buttons. (`interface` alone is a macro of the Windows headers.)
enum class SettingsPage : std::uint8_t { graphics, sound, gameplay, controls, interface_page, accessibility };

struct SettingsPageInfo {
    SettingsPage page{};
    std::string_view name{};  // the section of the one table; also what --settings-page takes
    Bilingual title{};
    Bilingual about{};  // one sentence: what is there
};
inline constexpr std::array<SettingsPageInfo, 6> kSettingsPages{{
    {SettingsPage::graphics,
     "graphics",
     {"Graphics", "Grafik"},
     {"The window, the picture, the films and the look of an old monitor.",
      "Das Fenster, das Bild, die Filme und das Aussehen eines alten Monitors."}},
    {SettingsPage::sound,
     "sound",
     {"Sound", "Audio"},
     {"How loud music, effects, clicks and films are, and how the music plays.",
      "Wie laut Musik, Effekte, Klicks und Filme sind und wie die Musik spielt."}},
    {SettingsPage::gameplay,
     "gameplay",
     {"Gameplay", "Spiel"},
     {"Rules and bug fixes, battles, saving, the end of the turn and helpers.",
      "Regeln und Korrekturen, Kämpfe, Speichern, Ende des Spielzugs und Helfer."}},
    {SettingsPage::controls,
     "controls",
     {"Controls", "Steuerung"},
     {"Your keys and the mouse.", "Deine Tasten und die Maus."}},
    {SettingsPage::interface_page,
     "interface",
     {"Interface", "Anzeige"},
     {"Language, help, and what the map, the lists, the messages and the battles show.",
      "Sprache, Hilfe und was Karte, Listen, Meldungen und Kämpfe zeigen."}},
    {SettingsPage::accessibility,
     "accessibility",
     {"Accessibility", "Barrierefreiheit"},
     {"Colours, larger boxes and calmer pictures.", "Farben, größere Fenster und ruhigere Bilder."}},
}};
[[nodiscard]] const SettingsPageInfo& settings_page_info(SettingsPage page) noexcept;
[[nodiscard]] std::optional<SettingsPage> settings_page_named(std::string_view name) noexcept;

// A small heading of the one table in both languages; an unknown one stays as it is (a test finds it).
[[nodiscard]] Bilingual setting_heading(std::string_view english) noexcept;
[[nodiscard]] bool has_setting_heading(std::string_view english) noexcept;

// The rows of `all` that stand on the page, in its order, each with its heading.
[[nodiscard]] std::vector<SettingRow> page_rows(SettingsPage page, std::span<const SettingRow> all);

}  // namespace openmoo2::ui
