// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The pages of the settings in the program (#540): every setting of the file stands on exactly one page, no value
// changes its meaning, what cannot be changed is dimmed, Classic has none of the pages.
#include "openmoo2/app/settings_host.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../platform/made_up_monitors.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/data_language.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/core/setting_places.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;

namespace {

// The rows of the program over a made-up monitor.
struct Pages {
    test::MadeUpDevice device;
    platform::DisplayControl control;
    mutable app::DisplayRows display;  // its rows act on the window
    app::PictureRow picture{[] { return render::Size{3840, 2160}; }};
    app::Session session;
    app::SettingsHost host;

    Pages() : control(device, start(device), {}, {640, 480}), display(control) {
        host.picture = &picture;
        host.sound_devices = [] { return std::vector<std::string>{"Speakers", "Headphones"}; };
        host.sound_channels = [] { return 8; };
    }
    static platform::StartPlan start(test::MadeUpDevice& device) {
        const platform::StartPlan plan = platform::plan_start(device.all, {.fullscreen = false});
        device.place(plan.window, false);
        return plan;
    }
    [[nodiscard]] std::vector<ui::SettingRow> all() const { return app::all_setting_rows(session, host, &display); }
    [[nodiscard]] ui::SettingRow row(std::string_view key) const {
        const auto rows = all();
        const auto at = std::ranges::find(rows, key, &ui::SettingRow::key);
        INFO(key);
        REQUIRE(at != rows.end());
        return *at;
    }
};

}  // namespace

TEST_CASE("settings pages: every setting of the file stands on exactly one page or says why not (#540)",
          "[app][settings]") {
    const Pages pages;
    const auto all = pages.all();
    std::map<std::string_view, std::vector<std::string_view>> shown;
    for (const ui::SettingsPageInfo& page : ui::kSettingsPages) {
        for (const ui::SettingRow& row : ui::page_rows(page.page, all)) {
            shown[row.key].push_back(page.name);
        }
    }
    const auto is_page = [](std::string_view section) { return ui::settings_page_named(section).has_value(); };
    for (const SettingPlace& place : kSettingPlaces) {
        INFO("'" << place.key << "' in section '" << place.section
                 << "': give it a row (ui/settings_rows.cpp) or a reason (core/setting_places.hpp)");
        if (is_page(place.section) && place.no_row.empty()) {
            CHECK(shown[place.key] == std::vector<std::string_view>{place.section});
        } else {
            CHECK(shown[place.key].empty());
        }
    }
    // The other way round: no key of the file is missing in the one table, no row stands outside of it.
    for (const ConfigKeyInfo& key : config_keys()) {
        INFO(key.key);
        CHECK(setting_place(key.key) != kNoSettingPlace);
    }
    for (const ui::SettingRow& row : all) {
        INFO("row '" << row.key << "' has no line in core/setting_places.hpp, or another row has the same key");
        CHECK(shown[row.key].size() == 1);
        CHECK(std::ranges::count(all, row.key, &ui::SettingRow::key) == 1);
    }
}

TEST_CASE("settings pages: a row writes the line of the file that bears its name (#540)", "[app][settings]") {
    const Pages pages;
    const auto line = [](const ComfortSettings& v, std::string_view key) {
        const std::string text = "\n" + format_comfort_settings(v);
        std::size_t at = text.find("\n" + std::string{key} + " = ");
        at = at == std::string::npos ? text.find("\n#" + std::string{key} + " = ") : at;  // its default (#1060)
        return at == std::string::npos ? std::string{} : text.substr(at + 1, text.find('\n', at + 1) - at - 1);
    };
    std::size_t checked = 0;
    for (const ui::SettingRow& row : pages.all()) {
        const bool own_store = row.key == "start_as" || row.key == "monitor" || row.key == "resolution" ||
                               row.key == "data_language" || row.standard;  // the languages: the test below
        // One percent of the old monitor sets the look to "own" too; the five are tested in settings_screen_test.cpp.
        const bool monitor_part = row.topic == "monitor" && row.kind == ui::SettingKind::volume;
        if (row.kind == ui::SettingKind::action || own_store || monitor_part) {
            continue;
        }
        INFO(row.key);
        ComfortSettings v;
        v.language_chosen = true;
        const std::string before = line(v, row.key);
        REQUIRE_FALSE(before.empty());
        REQUIRE(ui::step_setting(v, row, row.kind == ui::SettingKind::volume ? -1 : 0));
        CHECK(line(v, row.key) != before);
        ++checked;
    }
    CHECK(checked >= 89);  // ship initiative has no row any more (#940)
}

TEST_CASE("settings pages: the rules of the next game, and those of a running one only to read (#540)",
          "[app][settings][rules]") {
    Pages pages;
    CHECK(pages.row("last_rules_remake").value(Language::english) == "Recommended");
    CHECK_FALSE(app::setting_lock(pages.session, pages.row("last_rules_remake")));
    pages.session.last_rules_remake = std::vector<std::string>{};
    CHECK(pages.row("last_rules_remake").value(Language::german) == "Keine");
    CHECK(pages.row("open:changes").value(Language::german).starts_with("0 von "));
    // As many as the rules window has lines: a rule with several ways is one (#756), a setting of the galaxy, too
    // (#1693).
    const auto lines = std::ranges::count_if(sim::rule_option_registry(),
                                             [](const sim::RuleOptionDef& def) {
                                                 const sim::RuleChoice* const choice = sim::rule_choice_of(def.id);
                                                 return def.kind == sim::RuleOptionKind::opt &&
                                                        (choice == nullptr || choice->ways[1].id == def.id) &&
                                                        sim::galaxy_setting_of(def.id) == nullptr;
                                             }) +
                       static_cast<std::ptrdiff_t>(sim::galaxy_settings().size());
    CHECK(pages.row("open:changes").value(Language::english) == std::format("0 of {}", lines));
    // A number of monsters that only waits does not count (#1697).
    const auto changes = [&](std::vector<std::string> on) {
        pages.session.last_rules_remake = std::move(on);
        return pages.row("open:changes").value(Language::english);
    };
    const std::string none = changes({"opt.galaxy.no_space_monsters"});
    CHECK(changes({"opt.galaxy.no_space_monsters", "opt.galaxy.rare_space_monsters"}) == none);
    CHECK(changes({"opt.galaxy.no_wormholes", "opt.galaxy.rare_space_monsters"}) != none);
    // The word of a preset, and a list that was "Recommended" in the first version that remembered one (#1027).
    pages.session.last_rules_remake = std::vector<std::string>{"none"};
    CHECK(pages.row("last_rules_remake").value(Language::english) == "None");
    pages.session.last_rules_remake = std::vector<std::string>{
        "fix.design.miniaturization_loop", "fix.popup.colony_ship_count", "fix.research.ai_pick_nothing_finishable",
        "fix.research.chain_self_loop", "fix.specials.claimed_system_keeps_planets"};
    CHECK(pages.row("last_rules_remake").value(Language::english) == "Recommended");
    // The galaxy has a row of its own, with how many settings are others than the original's (#1691).
    CHECK_FALSE(app::setting_lock(pages.session, pages.row("open:galaxy")));
    CHECK(pages.row("open:galaxy").value(Language::english) == std::format("0 of {}", sim::galaxy_settings().size()));
    pages.session.last_rules_remake = std::vector<std::string>{"none", "opt.galaxy.double_stars"};
    CHECK(pages.row("open:galaxy").value(Language::german) == std::format("1 von {}", sim::galaxy_settings().size()));
    // In a game its own rules count, whatever is remembered for the next one.
    pages.session.in_game = true;
    pages.session.sidecar = save::Sidecar{};
    pages.session.sidecar->mode = save::SidecarMode::modern;
    pages.session.sidecar->options =
        sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
    CHECK(pages.row("last_rules_remake").value(Language::english) == "Recommended");
    CHECK(pages.row("last_rules_remake").label.en == "Rules of this game");
    for (const std::string_view key : {"last_rules_remake", "open:fixes", "open:changes", "open:galaxy"}) {
        CHECK(app::setting_lock(pages.session, pages.row(key)));
    }
    CHECK_FALSE(app::setting_lock(pages.session, pages.row("open:replay")));
    CHECK_FALSE(app::setting_lock(pages.session, pages.row("battle_grid")));
    pages.session.in_game = false;
    CHECK(app::setting_lock(pages.session, pages.row("open:replay")));
    pages.session.turn = std::make_shared<app::TurnRecord>();
    CHECK(app::setting_lock(pages.session, pages.row("battle_grid")));
    CHECK_FALSE(app::setting_lock(pages.session, pages.row("battle_numbers")));
}

TEST_CASE("settings pages: the speed of the fades is dimmed while \"No fades\" is on (#1552)", "[app][settings]") {
    Pages pages;
    ComfortSettings v;
    const ui::SettingRow fades = pages.row("fade_speed");
    CHECK_FALSE(app::lock_by_setting(v, fades));
    v.access.no_fades = true;
    CHECK(effective_comfort_settings(v, false).fade_speed == 0);  // what the page speaks of
    CHECK(app::lock_by_setting(v, fades));
    CHECK_FALSE(app::lock_by_setting(v, pages.row("animation_speed")));
    CHECK_FALSE(app::lock_by_setting(v, pages.row("access_no_fades")));
}

TEST_CASE("settings pages: the row of the look says when the command line sets it (#1555)", "[app][settings]") {
    Pages pages;
    const ui::SettingRow look = pages.row("monitor_look");
    CHECK_FALSE(app::note_on(look, pages.host, nullptr));
    bool given = true;
    pages.host.look_given = [&given] { return given; };
    auto state = platform::MonitorState::on;
    pages.host.monitor_state = [&state] { return state; };
    const auto note = app::note_on(look, pages.host, nullptr);
    REQUIRE(note);
    CHECK(note->en.find("command line") != std::string_view::npos);
    CHECK(note->de.find("Befehlszeile") != std::string_view::npos);
    CHECK_FALSE(app::note_on(pages.row("monitor_glow"), pages.host, nullptr));  // only the row of the look
    state = platform::MonitorState::unavailable;                                // nothing is drawn: that comes first
    CHECK(app::note_on(look, pages.host, nullptr)->en != note->en);
    state = platform::MonitorState::off;
    given = false;  // the player has chosen another one
    CHECK_FALSE(app::note_on(look, pages.host, nullptr));
}

TEST_CASE("settings pages: the natural names are dimmed while the chosen texts have none (#3052)", "[app][settings]") {
    Pages pages;
    const ui::SettingRow names = pages.row("natural_names");
    const app::TextLanguages both{.automatic = DataLanguage::english,
                                  .has = {DataLanguage::english, DataLanguage::german}};
    ComfortSettings v;  // the choice is "automatic"
    CHECK(app::names_lock(both, v, names));
    CHECK_FALSE(app::names_lock({.automatic = DataLanguage::german, .has = both.has}, v, names));
    CHECK(app::names_lock(app::text_languages(pages.session), v, names));  // no game data
    v.data_language = DataLanguage::german;
    CHECK_FALSE(app::names_lock(both, v, names));
    CHECK(app::names_lock({.automatic = DataLanguage::french, .has = {DataLanguage::french}}, v, names));
    for (const DataLanguage other :
         {DataLanguage::english, DataLanguage::french, DataLanguage::spanish, DataLanguage::italian}) {
        v.data_language = other;
        CHECK(app::names_lock(both, v, names));
        CHECK_FALSE(app::names_lock(both, v, pages.row("tooltips")));  // no other row
    }
    // On the page: another language in the line above dims or frees the row at once; its value stays.
    ui::SettingsScreen page(nullptr, ComfortSettings{}, nullptr,
                            {.rows = {pages.row("natural_names"), pages.row("tooltips")}});
    page.set_lock([&](const ui::SettingRow& row) { return app::names_lock(both, page.values(), row); });
    CHECK(page.explanation(0).en != names.help.en);  // the reason stands there
    page.change([](ComfortSettings& s) { s.data_language = DataLanguage::german; });
    CHECK(page.explanation(0).en == names.help.en);
    page.change([](ComfortSettings& s) { s.data_language = DataLanguage::english; });
    CHECK(page.explanation(0).en != names.help.en);
    CHECK(page.values().comforts.natural_names);
}

TEST_CASE("settings pages: the language of the game's texts offers what the data have (#1565)", "[app][settings]") {
    Pages pages;
    CHECK(app::setting_lock(pages.session, pages.row("data_language")));  // nothing to choose
    const auto dir = test::unique_root("settings-data-language");
    std::filesystem::create_directories(dir);
    for (const DataLanguage language : {DataLanguage::english, DataLanguage::french, DataLanguage::italian}) {
        const content::LanguageFiles& f = content::language_files(language);
        for (const std::string_view name : {f.e_strings, f.fonts, f.h_strings, f.others[0], f.others[1], f.others[2]}) {
            std::ofstream(dir / name) << "x";
        }
    }
    std::ofstream(dir / "LANGUAGE.INI") << "2";
    pages.session.files = std::make_unique<content::DataFiles>(dir);
    pages.session.files->choose_language(DataLanguage::italian);  // the choice of this run
    const ui::SettingRow row = pages.row("data_language");
    CHECK_FALSE(app::setting_lock(pages.session, row));
    ComfortSettings v;
    CHECK(ui::setting_choice_label(v, row).en == "Automatic (French)");
    std::vector<DataLanguage> seen;
    for (int k = 0; k < 4; ++k) {
        CHECK(ui::step_setting(v, row, 0));
        seen.push_back(v.data_language);
    }
    CHECK(seen == std::vector<DataLanguage>{DataLanguage::english, DataLanguage::french, DataLanguage::italian,
                                            DataLanguage::automatic});
    v.data_language = DataLanguage::spanish;  // chosen for another copy: automatic counts
    CHECK(ui::setting_choice_label(v, row).de == "Automatisch (Französisch)");
}

TEST_CASE("settings pages: waiting for the screen and the pointer belong to the program (#540)", "[app][settings]") {
    Pages pages;
    bool waits = false;
    int style = static_cast<int>(app::PointerStyle::original);
    pages.host.vsync = {.get = [&] { return waits; }, .set = [&](bool on) { waits = on; }};
    pages.host.pointer = {
        .get = [&] { return style; },
        .set = [&](int now) { style = now; },
        .race_name = [](std::size_t race) { return race == 4 ? std::string{} : std::format("R{}", race); }};
    ComfortSettings v;
    const ui::SettingRow vsync = pages.row("vsync");
    const ui::SettingRow pointer = pages.row("pointer");
    CHECK(ui::setting_choice_label(v, pointer).en == "The original's");
    CHECK(ui::step_setting(v, vsync, 0));
    CHECK(waits);
    // One after the other: the system's, the original's, one's own race, each race and the player's own files (#2426).
    std::vector<std::string> names;
    for (std::size_t i = 0; i < 17; ++i) {
        CHECK(ui::step_setting(v, pointer, 0));
        names.emplace_back(ui::setting_choice_label(v, pointer).de);
    }
    CHECK(names == std::vector<std::string>{"Dein Volk", "R0", "R1", "R2", "R3", "5", "R5", "R6", "R7", "R8", "R9",
                                            "R10", "R11", "R12", "Eigene Bilder", "Des Systems", "Des Originals"});
    CHECK(style == static_cast<int>(app::PointerStyle::original));
    CHECK(ui::step_setting(v, pointer, -1));
    CHECK(style == static_cast<int>(app::PointerStyle::system));
    CHECK(v == ComfortSettings{});
    CHECK(vsync.standard == 1);
    CHECK(pointer.standard == static_cast<int>(app::PointerStyle::system));
    // What the program has to say about the player's own files stands in place of the explanation.
    CHECK_FALSE(app::note_on(pointer, pages.host, nullptr));
    pages.host.pointer.note = [] { return std::optional{ui::Bilingual{"none", "keine"}}; };
    CHECK(app::note_on(pointer, pages.host, nullptr)->de == "keine");
    CHECK_FALSE(app::note_on(vsync, pages.host, nullptr));
}

TEST_CASE("settings pages: Classic has none, its game menu keeps the original's page (#540)", "[app][settings]") {
    Pages pages;
    app::GameMenuHost menu;
    app::install_settings_pages(pages.session, pages.host, menu, true);
    CHECK_FALSE(pages.session.settings_page);
    CHECK_FALSE(menu.remake_settings);
    app::install_settings_pages(pages.session, pages.host, menu, false);
    REQUIRE(pages.session.settings_page);
    CHECK(menu.remake_settings);
    // Without game data nothing opens, and nothing breaks.
    CHECK(pages.session.settings_page(ui::SettingsPage::sound).kind == ui::Transition::Kind::stay);
}

TEST_CASE("settings pages: every page opens by its name and closes back, texts fit (needs MOO2_LBX_DIR)",
          "[app][ui][native][settings][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Pages pages;
    pages.session.files = std::make_unique<content::DataFiles>(content::from_utf8(dir));
    pages.session.assets = std::make_unique<ui::Assets>(*pages.session.files);
    pages.host.display = &pages.control;
    pages.host.look_given = [] { return true; };  // its note is measured with the others
    auto red = std::make_shared<render::PointerFilm>();
    red->pictures.push_back({{32, 32}, {}});
    for (int i = 0; i < 32 * 32; ++i) {
        red->pictures[0].bytes.insert(red->pictures[0].bytes.end(), {255, 0, 0, 255});
    }
    pages.host.pointer.get = [] { return static_cast<int>(app::PointerStyle::own_files); };
    pages.host.pointer.picture = [red](int) { return render::PointerFilmPtr{red}; };
    app::GameMenuHost menu;
    app::install_settings_pages(pages.session, pages.host, menu, false);
    for (const Language language : {Language::english, Language::german}) {
        pages.session.language = language;
        for (const bool in_game : {false, true}) {
            pages.session.in_game = in_game;
            for (const ui::SettingsPageInfo& info : ui::kSettingsPages) {
                INFO(info.name);
                ui::Transition open = pages.session.settings_page(info.page);
                REQUIRE(open.kind == ui::Transition::Kind::push);
                auto* page = dynamic_cast<ui::SettingsScreen*>(open.next.get());
                REQUIRE(page != nullptr);
                CHECK(page->title().en == info.title.en);
                ui::Surface surface;
                surface.set_palette(page->art()->palette);
                page->draw(surface);
                const ui::NativePainter painter(surface, page->art()->palette, page->art()->fonts.get());
                const ui::TextLook body{.font = 2, .outline = 4, .hspace = 1};
                const ui::TextLook help{.font = 2};  // the explanations have the font's own, wider spacing
                const ui::TextLook heading{.font = 3, .outline = 4};
                const render::Rect line = page->layout().line(0);
                const std::int32_t room = line.x + line.w - page->layout().panel().at.x - ui::kMetalLabelX - 8;
                for (std::size_t i = 0; i < page->rows().size(); ++i) {
                    const ui::SettingRow& row = page->rows()[i];
                    INFO(row.key);
                    CHECK(painter.wrap(help, page->explanation(i).in(language), ui::kPageTextWidth).size() <= 3);
                    CHECK(painter.width(heading, row.heading.in(language)) <= room);
                    if (row.value) {
                        CHECK(painter.width(body, row.label.in(language)) + 10 +
                                  painter.width(body, row.value(language)) <=
                              room);
                    }
                    for (const ui::SettingChoice& choice : row.choices) {
                        CHECK(painter.width(body, row.label.in(language)) + 10 + (row.picture ? 21 : 0) +
                                  painter.width(body, choice.label.in(language)) <=
                              room);
                    }
                }
                // The small picture beside the name of the pointer (#2426): a square of one colour of 16 dots.
                const auto pointer = std::ranges::find(page->rows(), "pointer", &ui::SettingRow::key);
                CHECK((pointer != page->rows().end()) == (info.page == ui::SettingsPage::controls));
                if (pointer != page->rows().end()) {
                    std::size_t at = 0;
                    while (page->line_at(at)->heading ||
                           page->line_at(at)->row != static_cast<std::size_t>(pointer - page->rows().begin())) {
                        ++at;
                    }
                    const render::Rect row = page->layout().line(at);
                    const std::int32_t right = page->layout().panel().at.x + ui::kPageScrollLeft - 8 -
                                               painter.width(body, pointer->choices.back().label.in(language));
                    std::map<std::uint8_t, int> dots;
                    for (std::int32_t y = 0; y < row.h; ++y) {
                        for (std::int32_t x = right - 24; x < right - 3; ++x) {
                            ++dots[surface.pixels().at({x, row.y + y})];
                        }
                    }
                    CHECK(std::ranges::max(dots | std::views::values) == 16 * 16);
                }
                // What stands in place of the explanation of the picture size (#454): dimmed, too small, too large.
                const auto picture = std::ranges::find(page->rows(), "picture_size", &ui::SettingRow::key);
                CHECK((picture != page->rows().end()) == (info.page == ui::SettingsPage::graphics));
                for (const auto& [use, size] : {std::pair{Widescreen::off, 0}, std::pair{Widescreen::crisp, 1},
                                                std::pair{Widescreen::crisp, kPictureSizeMax}}) {
                    if (picture == page->rows().end()) {
                        break;
                    }
                    page->change([wide = use, chosen = size](ComfortSettings& v) {
                        v.widescreen = wide;
                        v.picture_size = chosen;
                    });
                    page->draw(surface);
                    const auto said = page->explanation(static_cast<std::size_t>(picture - page->rows().begin()));
                    INFO(said.in(language));
                    CHECK(said.en != picture->help.en);
                    CHECK(painter.wrap(help, said.in(language), ui::kPageTextWidth).size() <= 3);
                }
                // The same for the fades while "No fades" is on (#1552).
                if (const auto fades = std::ranges::find(page->rows(), "fade_speed", &ui::SettingRow::key);
                    fades != page->rows().end()) {
                    page->change([](ComfortSettings& v) { v.access.no_fades = true; });
                    page->draw(surface);
                    const auto said = page->explanation(static_cast<std::size_t>(fades - page->rows().begin()));
                    INFO(said.in(language));
                    CHECK(said.en != fades->help.en);
                    CHECK(painter.wrap(help, said.in(language), ui::kPageTextWidth).size() <= 3);
                }
                ui::InputEvent escape;
                escape.key = ui::Key::escape;
                CHECK(page->handle(escape).kind == ui::Transition::Kind::pop);
            }
        }
    }
}

TEST_CASE("settings pages: what the program wrote down while a page was open stays (#910)", "[app][settings]") {
    ComfortSettings page;  // the page's copy of the moment it was opened
    ComfortSettings stored = page;
    page.music_volume = 30;
    stored.tutorial_offered = stored.network_hint_read = true;
    stored.game.last_slot = 7;
    stored.game.new_game.players = 3;
    const ComfortSettings now = app::settings_of_page(page, stored);
    CHECK(now.tutorial_offered);
    CHECK(now.network_hint_read);
    // "Show tips again" on the page counts: a tip never comes while a page is open.
    stored.tip_wait_all_told = true;
    CHECK_FALSE(app::settings_of_page(page, stored).tip_wait_all_told);
    CHECK(now.game.last_slot == 7);
    CHECK(now.game.new_game.players == 3);
    CHECK(now.music_volume == 30);
}

TEST_CASE("settings pages: the sound devices of the moment, by names the fonts can write (#1875)", "[app][settings]") {
    app::Session session;
    std::vector<std::string> devices{"Lautsprecher (Realtek High Definition Audio)", "Kopfh\xC3\xB6rer \xE2\x84\xA2"};
    app::SettingsHost host;
    host.sound_devices = [&devices] { return devices; };
    auto rows = app::all_setting_rows(session, host, nullptr);
    const auto row = std::ranges::find(rows, "sound_device", &ui::SettingRow::key);
    REQUIRE(row != rows.end());
    ComfortSettings v;
    const auto shown = [&] { return ui::setting_choice_label(v, *row).en; };
    CHECK(shown() == "System default");
    CHECK(ui::step_setting(v, *row, 0));
    CHECK(v.sound_device == devices[0]);
    CHECK(shown() == "Lautsprecher (Realtek High");
    CHECK(ui::step_setting(v, *row, 0));
    CHECK(v.sound_device == devices[1]);
    CHECK(shown() == "Kopfh\xC3\xB6rer");
    // Pulled out: the choice stays, the page says so; back again.
    const std::string second = std::exchange(devices, {devices[0]}).back();
    row->choices = row->refresh();
    CHECK(v.sound_device == second);
    CHECK(shown() == "Not connected");
    devices.push_back(second);
    row->choices = row->refresh();
    CHECK(shown() == "Kopfh\xC3\xB6rer");
    CHECK(ui::step_setting(v, *row, 0));  // round to the first
    CHECK(v.sound_device.empty());
    v.sound_device = "never seen";
    CHECK(ui::step_setting(v, *row, 0));
    CHECK(v.sound_device.empty());
}

TEST_CASE("settings pages: only the speakers that the sound device has (#1879)", "[app][settings]") {
    app::Session session;
    int channels = 2;
    app::SettingsHost host;
    host.sound_channels = [&channels] { return channels; };
    const auto find = [](std::vector<ui::SettingRow>& rows, std::string_view key) {
        return std::ranges::find(rows, key, &ui::SettingRow::key);
    };
    auto rows = app::all_setting_rows(session, host, nullptr);
    CHECK_FALSE(find(rows, "music_rear")->there());
    const auto row = find(rows, "speakers");
    REQUIRE(row != rows.end());
    const auto labels = [&row] {
        std::string out;
        for (const ui::SettingChoice& choice : row->refresh()) {
            out += std::string{choice.label.en} + "|";
        }
        return out;
    };
    CHECK(labels() == "As the device|Two speakers|Headphones|");
    ComfortSettings v;
    const auto shown = [&] {
        row->choices = row->refresh();
        return ui::setting_choice_label(v, *row).en;
    };
    CHECK(shown() == "As the device");
    // Chosen where there were more: the choice stays, and the page says that it is not so now.
    v.speakers = Speakers::surround_71;
    CHECK(shown() == "Not with this device");
    channels = 6;
    CHECK(labels() == "As the device|Two speakers|Headphones|5.1|");
    CHECK(shown() == "Not with this device");
    channels = 8;
    CHECK(shown() == "7.1");
    CHECK(ui::step_setting(v, *row, 0));
    CHECK(v.speakers == Speakers::automatic);
    // Music from behind.
    auto more = app::all_setting_rows(session, host, nullptr);
    const auto rear = find(more, "music_rear");
    REQUIRE(rear != more.end());
    CHECK(rear->there());
    CHECK_FALSE(app::lock_by_setting(v, *rear));
    v.speakers = Speakers::headphones;
    CHECK(app::lock_by_setting(v, *rear));
    v.speakers = Speakers::surround_51;
    CHECK_FALSE(app::lock_by_setting(v, *rear));
    CHECK_FALSE(v.music_rear);
    CHECK(ui::step_setting(v, *rear, 0));
    CHECK(v.music_rear);
}

TEST_CASE("settings pages: the line for music from behind comes and goes with the device on the open page (#1879)",
          "[app][settings]") {
    app::Session session;
    int channels = 2;
    app::SettingsHost host;
    host.sound_channels = [&channels] { return channels; };
    ComfortSettings chosen;
    chosen.music_rear = true;
    ui::SettingsScreen page(
        nullptr, chosen, nullptr,
        {.rows = ui::page_rows(ui::SettingsPage::sound, app::all_setting_rows(session, host, nullptr))});
    const auto press = [&page](ui::Key which) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = which;
        static_cast<void>(page.handle(e));
        return page.focus() ? page.rows()[*page.focus()].key : std::string_view{};
    };
    for (int i = 0; i < 40; ++i) {
        press(ui::Key::up);
    }
    REQUIRE(press(ui::Key::up) == "master_volume");
    for (int i = 0; i < 40 && press(ui::Key::down) != "speakers"; ++i) {
    }
    CHECK(press(ui::Key::down) == "sound_places");  // two speakers: it is not there
    CHECK(press(ui::Key::up) == "speakers");
    channels = 6;
    // Below the line of the device, so nothing moves under the pointer that has just changed it.
    CHECK(press(ui::Key::down) == "music_rear");
    press(ui::Key::space);
    CHECK_FALSE(page.values().music_rear);
    for (int i = 0; i < 40; ++i) {
        press(ui::Key::down);
    }
    CHECK(press(ui::Key::down) == "open:own_sounds_list");  // the end stays the end
    while (press(ui::Key::up) != "music_rear") {
    }
    channels = 2;
    ui::InputEvent nothing;
    nothing.type = ui::InputEvent::Type::mouse_move;
    static_cast<void>(page.handle(nothing));
    CHECK_FALSE(page.focus());  // its line is gone
    std::size_t found = 0;
    for (const ui::SettingsLine& line : ui::settings_lines(page.rows())) {
        found += line.heading ? 1U : 0U;
        CHECK((line.heading || page.rows()[line.row].key != "music_rear"));
    }
    CHECK(found == 3);
}

// #2223: "Default" puts Speakers back, which frees the line of the music from behind: it goes back with the same press.
TEST_CASE("settings pages: one Default puts back a line it has just unlocked (#2223)", "[app][settings]") {
    app::Session session;
    app::SettingsHost host;
    host.sound_channels = [] { return 6; };
    ComfortSettings chosen;
    chosen.speakers = Speakers::headphones;
    chosen.music_rear = true;
    ui::SettingsScreen page(
        nullptr, chosen, nullptr,
        {.rows = ui::page_rows(ui::SettingsPage::sound, app::all_setting_rows(session, host, nullptr))});
    page.set_lock([&page](const ui::SettingRow& row) { return app::lock_by_setting(page.values(), row); });
    std::vector<std::string> released;
    page.set_released([&released](const std::vector<std::string>& keys) { released = keys; });
    ui::InputEvent standard;
    standard.type = ui::InputEvent::Type::key_down;
    standard.key = ui::Key::character;
    standard.character = 'd';
    static_cast<void>(page.handle(standard));
    CHECK(page.values().speakers == Speakers::automatic);
    CHECK_FALSE(page.values().music_rear);
    CHECK(std::ranges::find(released, "music_rear") != released.end());
}

// #2229: the line of the music from behind is not there while the chosen device has two speakers; Default goes back to
// the device of the system, which brings the line back, and puts it back too.
TEST_CASE("settings pages: one Default also puts back a line that its device brings back (#2229)", "[app][settings]") {
    app::Session session;
    app::SettingsHost host;
    std::string device = "headset";
    host.sound_devices = [] { return std::vector<std::string>{"headset"}; };
    host.sound_channels = [&device] { return device.empty() ? 6 : 2; };
    ComfortSettings chosen;
    chosen.sound_device = device;
    chosen.music_rear = true;
    ui::SettingsScreen page(
        nullptr, chosen, [&device](const ComfortSettings& v, bool) { device = v.sound_device; },
        {.rows = ui::page_rows(ui::SettingsPage::sound, app::all_setting_rows(session, host, nullptr))});
    page.set_lock([&page](const ui::SettingRow& row) { return app::lock_by_setting(page.values(), row); });
    std::vector<std::string> released;
    page.set_released([&released](const std::vector<std::string>& keys) { released = keys; });
    ui::InputEvent standard;
    standard.type = ui::InputEvent::Type::key_down;
    standard.key = ui::Key::character;
    standard.character = 'd';
    static_cast<void>(page.handle(standard));
    CHECK(page.values().sound_device.empty());
    CHECK_FALSE(page.values().music_rear);
    CHECK(std::ranges::find(released, "music_rear") != released.end());
}

TEST_CASE("settings pages: the echo of rooms is only offered where it works (#1880)", "[app][settings]") {
    app::Session session;
    app::SettingsHost host;
    const auto there = [&] {
        const auto rows = app::all_setting_rows(session, host, nullptr);
        return std::ranges::find(rows, "room_sound", &ui::SettingRow::key) != rows.end();
    };
    CHECK(there());  // a run without sound
    host.sound_rooms = [] { return true; };
    CHECK(there());
    host.sound_rooms = [] { return false; };
    CHECK_FALSE(there());
}
