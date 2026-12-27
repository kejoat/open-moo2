// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every button label of the Remake's own windows fits its button, in both languages, with the player's fonts (#295).
// Needs MOO2_LBX_DIR (owner's PC only).
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/build_lists_screen.hpp"
#include "openmoo2/ui/campaign_list_screen.hpp"
#include "openmoo2/ui/encyclopedia_screen.hpp"
#include "openmoo2/ui/find_screen.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/key_page_screen.hpp"
#include "openmoo2/ui/message_log_screen.hpp"
#include "openmoo2/ui/mods_screen.hpp"
#include "openmoo2/ui/note_screens.hpp"
#include "openmoo2/ui/rules_screen.hpp"
#include "openmoo2/ui/settings_screen.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tech_tree_screen.hpp"

using namespace openmoo2;

namespace {
// The bevel at each side of a button's face; a label inside it does not touch the socket.
constexpr std::int32_t kBevel = 5;
}  // namespace

TEST_CASE("button labels: every label of the own windows fits its button (needs MOO2_LBX_DIR)", "[ui][data][buttons]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    const auto loaded = ui::load_metal_art(assets);
    REQUIRE(loaded.has_value());
    auto art = std::make_shared<ui::MetalArt>(**loaded);
    std::size_t labels = 0;
    std::string wide;
    art->button.drawn = [&](std::string_view label, render::Rect button, std::int32_t width) {
        ++labels;
        if (width > button.w - 2 * kBevel) {
            wide += std::format("'{}' is {} wide, its button {}; ", label, width, button.w);
        }
    };
    ui::Surface surface;
    for (const Language language : {Language::english, Language::german}) {
        const ui::BuildListsArt lists{.metal = art, .names = {}, .language = language};
        ui::BuildListsScreen(lists, {}, {}, {}).draw(surface);
        ui::BuildListEditScreen(lists, {}, {}, {}).draw(surface);
        ui::BuildTargetsScreen(lists, "x", {}, {}).draw(surface);
        ui::FindScreen(art, {}, language, "x", {}).draw(surface);
        ui::NoteEditScreen(art, language, "x", {}, true, {}).draw(surface);
        ui::NotesScreen(art, language, {}, {}).draw(surface);
        ui::KeyPageScreen(art, {}, language, {}).draw(surface);
        ui::MessageLogScreen(art, {}, language, kAllEventKinds, {}).draw(surface);
        ui::CampaignListScreen(art, {{.title = "x"}}, "x", language, {}).draw(surface);
        ui::ModsScreen(art, {{.title = "x"}}, "x", language, {}).draw(surface);
        ComfortSettings settings;
        settings.language = language;
        ui::SettingsScreen(art, settings, {}, {.title = {"x", "x"}, .rows = ui::settings_rows()}).draw(surface);
        ui::SettingsScreen(art, settings, {}, {.title = {"x", "x"}, .rows = ui::settings_rows(), .menu = true})
            .draw(surface);
        const auto book = std::make_shared<const ui::Book>();
        ui::EncyclopediaScreen(art, book, language, {}, {}).draw(surface);
        ui::TechTreeScreen(art, std::vector<ui::TreeBranch>(8), language, {}).draw(surface);
        auto help = ui::open_help_window(assets, 339, {}, true);
        auto* box = dynamic_cast<ui::HelpWindow*>(help.get());
        REQUIRE(box != nullptr);
        box->set_more(339, art, language == Language::german ? "Enzyklopädie" : "Encyclopedia",
                      [] { return ui::Transition::stay(); });
        box->draw(surface);
    }
    CHECK(labels >= 40);
    INFO(wide);
    CHECK(wide.empty());
}

// The same action has the same German word in every window (#1519); Classic's rules window keeps its own.
TEST_CASE("button labels: one German word for closing, cancelling and accepting (needs MOO2_LBX_DIR)",
          "[ui][data][buttons]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    ui::Assets assets(files);
    const auto metal = ui::load_metal_art(assets);
    REQUIRE(metal.has_value());
    const auto console = ui::load_console_art(assets);
    REQUIRE(console.has_value());
    auto metal_art = std::make_shared<ui::MetalArt>(**metal);
    auto console_art = std::make_shared<ui::ConsoleArt>(**console);
    std::vector<std::string> seen;
    std::string wide;
    const auto hear = [&](std::string_view label, render::Rect button, std::int32_t width) {
        seen.emplace_back(label);
        if (width > button.w - 2 * kBevel) {
            wide += std::format("'{}' is {} wide, its button {}; ", label, width, button.w);
        }
    };
    metal_art->button.drawn = hear;
    console_art->button.drawn = hear;
    ui::Surface surface;
    const ui::BuildListsArt lists{.metal = metal_art, .names = {}, .language = Language::german};
    ui::BuildListsScreen(lists, {}, {}, {}).draw(surface);
    CHECK(seen == std::vector<std::string>{"Zuweisen", "Neu", "Ändern", "Löschen", "Schließen"});
    seen.clear();
    ui::BuildListEditScreen(lists, {}, {}, {}).draw(surface);
    CHECK(seen == std::vector<std::string>{"Aufträge", "Leeren", "Übernehmen", "Abbrechen"});
    seen.clear();
    ui::BuildTargetsScreen(lists, "x", {}, {}).draw(surface);
    CHECK(seen == std::vector<std::string>{"Alle", "Keine", "Zuweisen", "Abbrechen"});
    for (const auto& [mode, accept] :
         {std::pair{sim::RuleMode::remake, "Übernehmen"}, std::pair{sim::RuleMode::classic, "Weiter"}}) {
        seen.clear();
        ui::RulesScreen(console_art, sim::rule_option_registry(), mode, {}, nullptr, Language::german).draw(surface);
        CAPTURE(accept);
        REQUIRE(seen.size() >= 2);
        CHECK(seen[0] == "Zurück");
        CHECK(seen[1] == accept);
    }
    INFO(wide);
    CHECK(wide.empty());
}
