// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The rows of the settings pages (#161, #540, docs/design/settings.md): label, explanation, how to read and write the
// value. Where a row stands says core/setting_places.hpp, by its key. A new setting is a line there and, unless it is a
// switch of the shared tables in core/, an entry in settings_rows.cpp.
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/pointer_film.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// How a row is shown and stepped.
enum class SettingKind : std::uint8_t {
    volume,  // 0 .. 100 in steps of 10: ten segments
    choice,  // one of a few named values: shown at the right, a click takes the next one
    on_off,  // the switch in the left column
    action,  // opens a window: a click (or Space) asks the screen's action handler for setting_action() (#292)
};

// One named value of a choice row.
struct SettingChoice {
    int value = 0;
    Bilingual label{};
};

// One setting: its key, kind, texts in both languages and how to read and write it.
struct SettingRow {
    std::string_view key{};  // its line in core/setting_places.hpp: page, heading and order
    SettingKind kind = SettingKind::on_off;
    Bilingual label{};  // short: the heading above already names the group
    Bilingual help{};   // at most three lines below the list
    std::function<int(const ComfortSettings&)> get{};
    std::function<void(ComfortSettings&, int)> set{};
    std::span<const SettingChoice> choices{};  // choice rows only
    std::string_view topic{};                  // rows about which the program may have something to say ("monitor")
    std::optional<Bilingual> other{};          // choice rows: the label of a value that is none of the choices
    // What "Defaults" does where writing the fresh value is not it: an empty function = nothing.
    std::optional<std::function<void(ComfortSettings&)>> reset{};
    std::optional<int> standard{};                 // rows that are no ComfortSettings: the value "Defaults" gives them
    std::function<std::string(Language)> value{};  // action rows: what stands at the right
    std::function<std::span<const SettingChoice>()> refresh{};  // choices that change while the page is open
    std::function<bool()> there{};  // the row is only shown while this says yes; unset = always
    Bilingual heading{};            // filled in by page_rows() (settings_pages.hpp)
    // Choice rows: a small picture beside the value, the first one of the film (the mouse pointers, #2426).
    std::function<render::PointerFilmPtr(int value)> picture{};
    bool falls = false;   // choice rows: the largest comes first, so the wheel goes the other way (#2982)
    bool window = false;  // a change gives the window another size: the wheel waits until that is seen
};

// What an action row asks for: its key without "open:".
[[nodiscard]] std::string_view setting_action(const SettingRow& row) noexcept;

// Rows for members of ComfortSettings (or of a struct in it).
[[nodiscard]] SettingRow switch_row(std::string_view key, Bilingual label, Bilingual help,
                                    bool ComfortSettings::* flag);
template <class Part>
[[nodiscard]] SettingRow switch_row(std::string_view key, Bilingual label, Bilingual help, Part ComfortSettings::* part,
                                    bool Part::* flag) {
    return {key,
            SettingKind::on_off,
            label,
            help,
            [=](const ComfortSettings& v) { return v.*part.*flag ? 1 : 0; },
            [=](ComfortSettings& v, int on) { v.*part.*flag = on != 0; }};
}
[[nodiscard]] SettingRow volume_row(std::string_view key, Bilingual label, Bilingual help,
                                    int ComfortSettings::* percent);
[[nodiscard]] SettingRow choice_row(std::string_view key, Bilingual label, Bilingual help,
                                    std::span<const SettingChoice> choices, int ComfortSettings::* value);
[[nodiscard]] SettingRow action_row(std::string_view key, Bilingual label, Bilingual help);

// Every row this module knows, in no order: settings_pages.hpp sorts them. The program adds those of the window and of
// the rules (app/settings_host.hpp).
[[nodiscard]] const std::vector<SettingRow>& settings_rows();

// The next value up (+1) or down (-1), or around (0: what a click does): volumes by 10, choices to the next listed
// value (from a hand-edited value in between to the next listed one), switches on / off. False when nothing changed.
bool step_setting(ComfortSettings& values, const SettingRow& row, int direction);
// The label of the listed choice closest to the value.
[[nodiscard]] Bilingual setting_choice_label(const ComfortSettings& values, const SettingRow& row);
// What the page writes: that label; where the choices are numbers, the number itself (the file may name others).
[[nodiscard]] std::string setting_choice_text(const ComfortSettings& values, const SettingRow& row, Language language);

}  // namespace openmoo2::ui
