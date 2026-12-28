// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/settings_pages.hpp"

#include <algorithm>

#include "openmoo2/core/setting_places.hpp"

namespace openmoo2::ui {
namespace {

// The headings of setting_places.hpp that have rows below them.
constexpr std::array<Bilingual, 26> kHeadings{{
    {"Window", "Fenster"},
    {"Movement", "Bewegung"},
    {"Films", "Filme"},
    {"Old monitor", "Alter Monitor"},
    {"Volume", "Lautstärke"},
    {"Music", "Musik"},
    {"Output", "Ausgabe"},
    {"Rules", "Regeln"},
    {"Battles", "Kämpfe"},
    {"Saving", "Speichern"},
    {"End of the turn", "Ende des Spielzugs"},
    {"A run of turns stops at", "Was einen Durchlauf anhält"},
    {"Helpers", "Helfer"},
    {"Recording", "Aufzeichnung"},
    {"Keys", "Tasten"},
    {"Mouse", "Maus"},
    {"Language", "Sprache"},
    {"Help and search", "Hilfe und Suche"},
    {"Galaxy map", "Sternenkarte"},
    {"Lists and boxes", "Listen und Fenster"},
    {"Messages", "Meldungen"},
    {"Leaders", "Anführer"},
    {"Pictures", "Bilder"},
    {"Battle", "Kampf"},
    {"Colours", "Farben"},
    {"Reading and rest", "Lesbarkeit und Bewegung"},
}};

const Bilingual* find_heading(std::string_view english) noexcept {
    const auto at = std::ranges::find(kHeadings, english, &Bilingual::en);
    return at == kHeadings.end() ? nullptr : &*at;
}

}  // namespace

const SettingsPageInfo& settings_page_info(SettingsPage page) noexcept {
    return kSettingsPages[static_cast<std::size_t>(page)];
}

std::optional<SettingsPage> settings_page_named(std::string_view name) noexcept {
    const auto at = std::ranges::find(kSettingsPages, name, &SettingsPageInfo::name);
    return at == kSettingsPages.end() ? std::nullopt : std::optional{at->page};
}

Bilingual setting_heading(std::string_view english) noexcept {
    const Bilingual* found = find_heading(english);
    return found != nullptr ? *found : Bilingual{english, english};
}

bool has_setting_heading(std::string_view english) noexcept {
    return find_heading(english) != nullptr;
}

// Goes through the one table, so its order is the page's.
std::vector<SettingRow> page_rows(SettingsPage page, std::span<const SettingRow> all) {
    const std::string_view section = settings_page_info(page).name;
    std::vector<SettingRow> out;
    for (const SettingPlace& place : kSettingPlaces) {
        if (place.section != section || !place.no_row.empty()) {
            continue;
        }
        const auto row = std::ranges::find(all, place.key, &SettingRow::key);
        if (row != all.end()) {
            out.push_back(*row);
            out.back().heading = setting_heading(place.heading);
        }
    }
    return out;
}

}  // namespace openmoo2::ui
