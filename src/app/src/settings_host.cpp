// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/settings_host.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <iterator>
#include <memory>
#include <span>
#include <utility>

#include "game_inputs.hpp"
#include "openmoo2/app/own_files_list.hpp"
#include "openmoo2/app/running_rules.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/data_language.hpp"
#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/german_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/setting_places.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/ui/battle_panel_preview.hpp"
#include "openmoo2/ui/battle_panel_screen.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/key_page_screen.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kPointerKey = "pointer";
constexpr std::string_view kProgramTopic = "program";
constexpr std::string_view kRulesKey = "last_rules_remake";
constexpr std::string_view kFixesKey = "open:fixes";
constexpr std::string_view kChangesKey = "open:changes";
constexpr std::string_view kGalaxyKey = "open:galaxy";
constexpr std::string_view kReplayKey = "open:replay";
constexpr std::string_view kTipsKey = "open:tips";
constexpr std::string_view kBattleTopic = "battle-switch";  // ui/settings_rows.cpp

// The game's fonts have the signs of a typewriter and the umlauts; a long name is cut.
constexpr std::size_t kDeviceLabelRoom = 26;

std::string sound_device_label(std::string_view name) {
    constexpr std::array<std::string_view, 7> kMore{"ä", "ö", "ü", "Ä", "Ö", "Ü", "ß"};
    std::string out;
    std::size_t signs = 0;
    for (std::size_t i = 0; i < name.size() && signs < kDeviceLabelRoom;) {
        if (name[i] >= ' ' && name[i] <= '~') {
            out += name[i++];
            ++signs;
            continue;
        }
        const auto more =
            std::ranges::find_if(kMore, [&](std::string_view m) { return name.substr(i).starts_with(m); });
        if (more != kMore.end()) {
            out += *more;
            ++signs;
            i += more->size();
        } else {
            ++i;
        }
    }
    out.erase(out.find_last_not_of(' ') + 1);
    return out.empty() ? std::string{"?"} : out;
}

// The rules the page shows: those of the running game, else what the next new game starts with.
struct ShownRules {
    sim::RuleMode mode = sim::RuleMode::remake;
    std::vector<std::string> on{};
};

ShownRules shown_rules(const Session& session) {
    ShownRules out;
    if (session.in_game) {
        out.on = known_ones(active_rule_options(session));
        if (session.game_is_classic()) {
            out.mode = sim::RuleMode::classic;
        }
    } else {
        out.on = remembered_rules(session, out.mode);
    }
    std::ranges::sort(out.on);
    return out;
}

std::string preset_word(const ShownRules& rules, Language language) {
    const sim::RulePreset preset = sim::detect_preset(sim::rule_option_registry(), rules.mode, rules.on);
    return std::string{ui::rules_preset_title(preset).in(language)};
}

// "3 of 31": switched on and available, as the rules window counts them; the ways of one rule exclude each other.
std::string count_words(const ShownRules& rules, sim::RuleOptionKind kind, Language language) {
    std::size_t on = 0;
    std::size_t all = 0;
    for (const sim::RuleOptionDef& def : sim::rule_option_registry()) {
        if (def.kind == kind && sim::selectable_in(def, rules.mode)) {
            all += sim::has_rule_line(def) ? 1U : 0U;
            const sim::GalaxySetting* const setting = sim::galaxy_setting_of(def.id);
            const bool idle = setting != nullptr && sim::galaxy_setting_idle(*setting, rules.on);
            on += std::ranges::binary_search(rules.on, def.id) && !idle ? 1U : 0U;
        }
    }
    return language == Language::german ? std::format("{} von {}", on, all) : std::format("{} of {}", on, all);
}

// "2 of 11": how many settings of the galaxy are others than the original's.
std::string galaxy_words(const ShownRules& rules, Language language) {
    const auto settings = sim::galaxy_settings();
    const auto other = std::ranges::count_if(settings, [&rules](const sim::GalaxySetting& setting) {
        return sim::galaxy_setting_shown(setting, rules.on) != setting.original();
    });
    return language == Language::german ? std::format("{} von {}", other, settings.size())
                                        : std::format("{} of {}", other, settings.size());
}

void add_rules_rows(std::vector<ui::SettingRow>& rows, const Session& session) {
    const bool running = session.in_game;
    rows.push_back(
        ui::action_row(kRulesKey,
                       running ? ui::Bilingual{"Rules of this game", "Regeln dieses Spiels"}
                               : ui::Bilingual{"Rules of the next game", "Regeln des nächsten Spiels"},
                       running ? ui::Bilingual{"What this game goes by. Rules that do no harm to a running game can be "
                                               "changed. A click opens the list.",
                                               "Wonach dieses Spiel läuft. Regeln, die einem laufenden Spiel nicht "
                                               "schaden, kannst du ändern. Ein Klick öffnet die Liste."}
                               : ui::Bilingual{"What a new game starts with; you are asked again before it. A click "
                                               "opens the list.",
                                               "Womit ein neues Spiel beginnt; davor wirst du noch einmal gefragt. "
                                               "Ein Klick öffnet die Liste."}));
    rows.back().value = [&session](Language l) { return preset_word(shown_rules(session), l); };
    rows.push_back(
        ui::action_row(kFixesKey, {"Bug fixes...", "Korrekturen..."},
                       {"Bugs of the original that are fixed, each with its explanation and a switch.",
                        "Fehler des Originals, die behoben sind, jeder mit seiner Erklärung und einem Schalter."}));
    rows.back().value = [&session](Language l) {
        return count_words(shown_rules(session), sim::RuleOptionKind::fix, l);
    };
    rows.push_back(ui::action_row(
        kChangesKey, {"Rule changes...", "Änderungen..."},
        {"Changes and additions the original never had, ship initiative, and the settings of the galaxy.",
         "Änderungen und Zusätze, die es im Original nie gab, die Schiffsinitiative und die "
         "Einstellungen der Galaxie."}));
    rows.back().value = [&session](Language l) {
        return count_words(shown_rules(session), sim::RuleOptionKind::opt, l);
    };
    rows.push_back(ui::action_row(
        kGalaxyKey, {"Galaxy changes...", "Galaxie..."},
        {"How the galaxy of the next game is made: stars, planets, monsters and its shape. The number: how many are "
         "not as in the original.",
         "Wie die Galaxie des nächsten Spiels entsteht: Sterne, Planeten, Monster und ihre Form. Die Zahl: wie viele "
         "anders sind als im Original."}));
    rows.back().value = [&session](Language l) { return galaxy_words(shown_rules(session), l); };
}

// The language of the original's texts (#1565): what the open game data have, and first the automatic choice with the
// language it finds. The numbers: 0 = automatic, else 1 + the language.
constexpr std::string_view kTextsKey = "data_language";
constexpr std::array<ui::Bilingual, kDataLanguages> kAutomaticTexts{
    {{"Automatic (English)", "Automatisch (Englisch)"},
     {"Automatic (German)", "Automatisch (Deutsch)"},
     {"Automatic (French)", "Automatisch (Französisch)"},
     {"Automatic (Spanish)", "Automatisch (Spanisch)"},
     {"Automatic (Italian)", "Automatisch (Italienisch)"}}};

// Whether the player reads Polish, and the copy has the file with that name: its sentences are English.
bool wants_polish(const Session& session) {
    return session.files && content::computer_language() == "pl" &&
           content::has_polish_file([&](std::string_view name) { return session.files->file_path(name).has_value(); });
}

ui::SettingRow data_language_row(const Session& session) {
    // The choices live as long as the row: get() and set() hold them.
    const auto choices = std::make_shared<std::vector<ui::SettingChoice>>();
    const TextLanguages texts = text_languages(session);
    choices->push_back({0, kAutomaticTexts[static_cast<std::size_t>(texts.automatic)]});
    for (const DataLanguage l : texts.has) {
        const DataLanguageWord& word = data_language_word(l);
        choices->push_back({1 + static_cast<int>(l), {word.english, word.german}});
    }
    const bool polish = wants_polish(session);
    ui::SettingRow row{
        kTextsKey,
        ui::SettingKind::choice,
        {"Texts of the game", "Texte des Spiels"},
        polish ? ui::Bilingual{"The original was never translated into Polish; English is there. Applies from the next "
                               "start of the program on.",
                               "Das Original gab es nie auf Polnisch; Englisch ist da. Gilt ab dem nächsten Start des "
                               "Programms."}
               : ui::Bilingual{"Applies from the next start of the program on. Your saves still work, "
                               "names in them keep their "
                               "language; recorded turns only play in the language they were played in.",
                               "Gilt ab dem nächsten Start des Programms. Spielstände lassen sich weiter laden, Namen "
                               "darin "
                               "behalten "
                               "ihre Sprache; Aufzeichnungen laufen nur in der Sprache, in der gespielt wurde."},
        [choices](const ComfortSettings& v) {
            const int number = v.data_language == DataLanguage::automatic ? 0 : 1 + static_cast<int>(v.data_language);
            return std::ranges::find(*choices, number, &ui::SettingChoice::value) != choices->end() ? number : 0;
        },
        [choices](ComfortSettings& v, int number) {
            v.data_language = number <= 0 ? DataLanguage::automatic : static_cast<DataLanguage>(number - 1);
        },
        *choices};
    row.reset = std::function<void(ComfortSettings&)>{};  // "Defaults" leaves it, as the language above it
    return row;
}

// The sound devices of this computer (#1875). The numbers: 0 = the system's default, else 1 + the place in the list;
// -1 = the chosen one is not there.
constexpr std::string_view kSoundDeviceKey = "sound_device";

struct SoundDevices {
    std::vector<std::string> names{};
    std::vector<std::string> labels{};
    std::vector<ui::SettingChoice> choices{};

    void take(std::vector<std::string> now) {
        names = std::move(now);
        labels.clear();
        labels.reserve(names.size());  // the choices point into them
        choices = {{0, {"System default", "Standard des Systems"}}};
        for (const std::string& name : names) {
            const std::string& label = labels.emplace_back(sound_device_label(name));
            choices.push_back({static_cast<int>(choices.size()), {label, label}});
        }
    }
};

ui::SettingRow sound_device_row(const SettingsHost& host) {
    const auto devices = std::make_shared<SoundDevices>();
    devices->take(host.sound_devices ? host.sound_devices() : std::vector<std::string>{});
    ui::SettingRow row{
        kSoundDeviceKey,
        ui::SettingKind::choice,
        {"Device", "Gerät"},
        {"Where the sound is played. What plays goes on there at once. A device that is not there counts as the "
         "system's "
         "default until it is back.",
         "Wo der Ton zu hören ist. Was gerade spielt, läuft dort sofort weiter. Fehlt das Gerät, gilt der Standard des "
         "Systems, bis es wieder da ist."},
        [devices](const ComfortSettings& v) {
            if (v.sound_device.empty()) {
                return 0;
            }
            const auto at = std::ranges::find(devices->names, v.sound_device);
            return at == devices->names.end() ? -1 : 1 + static_cast<int>(at - devices->names.begin());
        },
        [devices](ComfortSettings& v, int number) {
            const auto at = static_cast<std::size_t>(std::max(number, 0));
            v.sound_device = at == 0 || at > devices->names.size() ? std::string{} : devices->names[at - 1];
        },
        devices->choices};
    row.other = ui::Bilingual{"Not connected", "Nicht angeschlossen"};
    row.refresh = [devices, &host] {
        if (host.sound_devices) {
            if (auto now = host.sound_devices(); now != devices->names) {
                devices->take(std::move(now));
            }
        }
        return std::span<const ui::SettingChoice>{devices->choices};
    };
    return row;
}

// What the player listens with (#1879): only what the device of the moment has.
constexpr std::string_view kSpeakersKey = "speakers";
constexpr std::string_view kRearKey = "music_rear";

// The row of ui/settings_rows.cpp has them all, 5.1 and 7.1 last.
std::span<const ui::SettingChoice> speakers_for(std::span<const ui::SettingChoice> all, int channels) {
    return all.first(all.size() - (channels >= 8 ? 0U : channels >= 6 ? 1U : 2U));
}

void fit_speaker_rows(std::vector<ui::SettingRow>& rows, const SettingsHost& host) {
    const auto channels = [&host] { return host.sound_channels ? host.sound_channels() : 2; };
    if (const auto rear = std::ranges::find(rows, kRearKey, &ui::SettingRow::key); rear != rows.end()) {
        rear->there = [channels] { return channels() >= 6; };  // also when the device changes on the open page
    }
    if (host.sound_rooms && !host.sound_rooms()) {
        std::erase_if(rows, [](const ui::SettingRow& row) { return row.key == "room_sound"; });
    }
    const auto row = std::ranges::find(rows, kSpeakersKey, &ui::SettingRow::key);
    if (row != rows.end()) {
        const auto all = row->choices;
        row->choices = speakers_for(all, channels());
        row->other = ui::Bilingual{"Not with this device", "Nicht mit diesem Gerät"};
        row->refresh = [all, channels] { return speakers_for(all, channels()); };
    }
}

// The names of the mouse pointers, with the peoples' names of the player's data (#2426).
struct PointerNames {
    std::vector<std::string> races{};
    std::vector<ui::SettingChoice> choices{};  // point into `races`

    explicit PointerNames(const SettingsHost::PointerRow& host) {
        constexpr int kFirst = static_cast<int>(PointerStyle::first_race);
        constexpr int kLast = static_cast<int>(PointerStyle::last_race);
        for (int style = kFirst; style <= kLast; ++style) {
            const auto race = static_cast<std::size_t>(style - kFirst);
            std::string name = host.race_name ? host.race_name(race) : std::string{};
            races.push_back(name.empty() ? std::format("{}", race + 1) : std::move(name));
        }
        choices = {{static_cast<int>(PointerStyle::system), {"The system's", "Des Systems"}},
                   {static_cast<int>(PointerStyle::original), {"The original's", "Des Originals"}},
                   {static_cast<int>(PointerStyle::own_race), {"Your race", "Dein Volk"}}};
        for (std::size_t race = 0; race < races.size(); ++race) {
            choices.push_back({kFirst + static_cast<int>(race), {races[race], races[race]}});
        }
        choices.push_back({static_cast<int>(PointerStyle::own_files), {"Own pictures", "Eigene Bilder"}});
    }
};

ui::SettingRow pointer_row(const SettingsHost& host) {
    const auto names = std::make_shared<const PointerNames>(host.pointer);
    ui::SettingRow row{
        kPointerKey,
        ui::SettingKind::choice,
        {"Mouse pointer", "Mauszeiger"},
        {"That of your system, of the original game or of a race. Your race = the original's until a "
         "game has started. Own pictures: PNG files in the folder pictures/pointers beside your saves.",
         "Der des Systems, des Originals oder eines Volkes (deines erst im Spiel). Eigene Bilder: PNG-Dateien im "
         "Ordner pictures/pointers neben den Spielständen."},
        [names, &host](const ComfortSettings&) { return host.pointer.get ? host.pointer.get() : 0; },
        [&host](ComfortSettings&, int style) {
            if (host.pointer.set) {
                host.pointer.set(style);
            }
        },
        names->choices,
        host.pointer.named ? kProgramTopic : std::string_view{}};
    row.standard = static_cast<int>(PointerStyle::system);
    row.picture = host.pointer.picture;
    return row;
}

// Settings of the program itself that the player can change while it runs.
void add_program_rows(std::vector<ui::SettingRow>& rows, const SettingsHost& host) {
    const auto get = [](const SettingsHost::ProgramSwitch& what) {
        return [&what](const ComfortSettings&) { return what.get && what.get() ? 1 : 0; };
    };
    const auto put = [](const SettingsHost::ProgramSwitch& what) {
        return [&what](ComfortSettings&, int on) {
            if (what.set) {
                what.set(on != 0);
            }
        };
    };
    rows.push_back({"vsync",
                    ui::SettingKind::on_off,
                    {"No tearing (VSync)", "Bild ohne Risse (VSync)"},
                    {"The picture changes in step with the monitor, so it does not tear.",
                     "Das Bild wechselt im Takt des Monitors, so reißt es nicht."},
                    get(host.vsync),
                    put(host.vsync),
                    {},
                    host.vsync.named ? kProgramTopic : std::string_view{}});
    rows.back().standard = 1;
    rows.push_back(pointer_row(host));
}

// What the page says about the look of an old monitor when it cannot be drawn as wanted (#307).
std::optional<ui::Bilingual> monitor_note(const ui::SettingRow& row, platform::MonitorState state) {
    if (row.topic != "monitor") {
        return std::nullopt;
    }
    switch (state) {
        case platform::MonitorState::unavailable:
        case platform::MonitorState::failed:
            return ui::Bilingual{
                "Not possible on this computer (no suitable graphics card): the picture stays plain.",
                "Auf diesem Computer nicht möglich (keine geeignete Grafikkarte): Das Bild bleibt, wie "
                "es ist."};
        case platform::MonitorState::too_slow:
            return ui::Bilingual{"Switched off: the graphics card was too slow for it.",
                                 "Abgeschaltet: Die Grafikkarte war dafür zu langsam."};
        case platform::MonitorState::cheap:
            return ui::Bilingual{"The graphics card is slow: no colour stripes and no curve.",
                                 "Die Grafikkarte ist langsam: ohne Farbstreifen und Wölbung."};
        case platform::MonitorState::small:
            return ui::Bilingual{
                "Too small for scanlines or colour stripes: make the window or the picture size larger.",
                "Zu klein für Bildzeilen oder Farbstreifen: Vergrößere das Fenster oder die Bildgröße."};
        case platform::MonitorState::off:
        case platform::MonitorState::on:
            break;
    }
    return std::nullopt;
}

}  // namespace

std::optional<ui::Bilingual> note_on(const ui::SettingRow& row, const SettingsHost& host, const DisplayRows* display) {
    if (row.topic == kProgramTopic) {
        return ui::Bilingual{"Applies only until you quit: at the next start the command line decides again.",
                             "Gilt nur, bis du das Spiel beendest: Beim Start entscheidet die Befehlszeile."};
    }
    if (row.key == kPointerKey && host.pointer.note) {
        if (const auto note = host.pointer.note()) {
            return note;
        }
    }
    if (display != nullptr) {
        if (const auto note = display->note(row)) {
            return note;
        }
    }
    if (host.picture != nullptr) {
        if (const auto note = host.picture->note(row)) {
            return note;
        }
    }
    if (host.monitor_state) {
        if (const auto note = monitor_note(row, host.monitor_state())) {
            return note;
        }
    }
    if (row.key == "monitor_look" && host.look_given && host.look_given()) {  // the row shows the file's value (#1555)
        return ui::Bilingual{
            "The command line sets the look for now. Choose another one here, then Off, to switch it off.",
            "Das Aussehen kommt gerade von der Befehlszeile. Wähle hier ein anderes und dann Aus, um es abzuschalten."};
    }
    return std::nullopt;
}

namespace {

// What stands behind the explanation of a row: tiles of a battle that have no room now (#891).
std::optional<ui::Bilingual> remark_on(const ui::SettingRow& row, const SettingsHost& host) {
    if (!host.canvas || !host.values) {
        return std::nullopt;
    }
    const std::int32_t width = std::min(host.canvas().w, ui::kTacticalLargestCanvas.w);
    return ui::battle_tiles_note(row.key, width, host.values().comforts);
}

bool is_rules_row(const ui::SettingRow& row) {
    return row.key == kRulesKey || row.key == kFixesKey || row.key == kChangesKey;
}

// The pictures of a dialog, or what is missing.
Expected<std::shared_ptr<const ui::MetalArt>, std::string> dialog_art(Session& session) {
    if (!session.assets) {
        return Unexpected<std::string>{"the settings need the game's pictures: no data folder is open"};
    }
    return ui::load_metal_art(*session.assets);
}

// The small picture of a battle's panel (#1099); without it the page still works.
std::shared_ptr<ui::BattlePanelPreview> panel_preview(Session& session, Language language) {
    if (!session.assets || !session.rules) {
        return nullptr;
    }
    const auto rules = play_rules(session);
    auto preview = ui::load_battle_panel_preview(*session.assets,
                                                 std::make_shared<const ui::PreviewRules>(ui::PreviewRules{
                                                     rules->combat, rules->tactical, rules->design, rules->battle}),
                                                 language);
    if (!preview) {
        OPENMOO2_LOG_WARN("app", "battle panel page: no picture of the panel: {}", preview.error());
        return nullptr;
    }
    return *std::move(preview);
}

// What a click on an action row opens.
ui::Transition open_window(Session& session, const SettingsHost& host, ui::SettingsScreen& page,
                           std::string_view what) {
    const bool rules = what == kRulesKey || what == "fixes" || what == "changes" || what == "galaxy";
    if (rules) {
        if (host.setting_up && !host.setting_up()) {
            session.new_game_mods = {};  // of a new game that was left: its numbers name no galaxy here
        }
        auto window = open_rules_of_settings(
            session, what == "changes" || what == "galaxy" ? ui::RulesPage::changes : ui::RulesPage::fixes,
            [&page](const std::vector<std::string>& ids) {
                page.change([&ids](ComfortSettings& v) {
                    v.last_rules_remake = ids;
                    v.moved_settings = kMovedSettings;
                });
            },
            !host.over_map || host.over_map(),
            [&page](const OwnRuleSets& sets) { page.change([&sets](ComfortSettings& v) { v.own_rules = sets; }); },
            what == "galaxy");
        if (!window) {
            return cannot_open(session, window.error());
        }
        return ui::Transition::push(std::move(*window));
    }
    if (what == "keys") {
        return ui::Transition::push(std::make_unique<ui::KeyPageScreen>(
            page.art(), page.values().keys, page.values().language,
            [&page](const KeyBindings& keys) { page.change([&keys](ComfortSettings& v) { v.keys = keys; }); }));
    }
    if (what == "tips") {
        page.change([](ComfortSettings& v) { v.tip_wait_all_told = false; });
        return ui::Transition::stay();
    }
    if (what == "own_sounds_list" || what == "own_pictures_list") {
        auto list = open_own_files(session, host,
                                   what == "own_sounds_list" ? ui::OwnFilesPage::sounds : ui::OwnFilesPage::pictures);
        return list ? ui::Transition::push(std::move(*list)) : cannot_open(session, list.error());
    }
    if (what == "battle_panel") {
        const ComfortFeatures& now = page.values().comforts;
        const auto width = [&host] {
            return host.canvas ? std::min(host.canvas().w, ui::kTacticalLargestCanvas.w) : ui::kScreenSize.w;
        };
        auto screen = std::make_unique<ui::BattlePanelScreen>(
            page.art(), now.battle_panel, width(), now.battle_numbers, page.values().language,
            [&page](const BattlePanelTiles& tiles) {
                page.change([&tiles](ComfortSettings& v) { v.comforts.battle_panel = tiles; });
            });
        screen->set_width_now(width);
        screen->set_preview(panel_preview(session, page.values().language));
        return ui::Transition::push(std::move(screen));
    }
    return host.other ? host.other(what) : ui::Transition::stay();
}

// A dialog as a transition; without game data nothing opens.
ui::Transition opened(Session& session, Expected<std::unique_ptr<ui::Screen>, std::string> screen) {
    if (!screen) {
        return cannot_open(session, screen.error());
    }
    return ui::Transition::push(std::move(*screen));
}

}  // namespace

void install_settings_pages(Session& session, const SettingsHost& host, GameMenuHost& menu, bool classic) {
    if (classic) {
        return;
    }
    session.settings_page = [&session, &host](ui::SettingsPage page) {
        return opened(session, open_settings_page(session, host, page));
    };
    menu.remake_settings = [&session] { return opened(session, open_settings_menu(session)); };
}

std::vector<ui::SettingRow> all_setting_rows(const Session& session, const SettingsHost& host, DisplayRows* display) {
    std::vector<ui::SettingRow> rows = ui::settings_rows();
    if (display != nullptr) {
        rows.insert(rows.end(), display->rows().begin(), display->rows().end());
        const auto wide = std::ranges::find(rows, "widescreen", &ui::SettingRow::key);
        if (wide != rows.end()) {
            wide->set = [set = wide->set, display](ComfortSettings& v, int number) {
                set(v, number);
                display->choose_widescreen(v.widescreen);
            };
        }
    }
    if (host.picture != nullptr) {
        rows.push_back(host.picture->row());
    }
    rows.push_back(data_language_row(session));
    rows.push_back(sound_device_row(host));
    fit_speaker_rows(rows, host);
    add_program_rows(rows, host);
    add_rules_rows(rows, session);
    return rows;
}

ComfortSettings settings_of_page(const ComfortSettings& page, const ComfortSettings& stored) {
    ComfortSettings out = page;
    out.game.last_slot = stored.game.last_slot;
    out.game.declined_states = stored.game.declined_states;
    out.game.load_folder = stored.game.load_folder;
    out.game.allowed_scripts = stored.game.allowed_scripts;
    out.game.mod_panels = stored.game.mod_panels;
    out.game.mod_orders = stored.game.mod_orders;
    out.game.new_game = stored.game.new_game;
    out.tutorial_offered = stored.tutorial_offered;
    out.network_hint_read = stored.network_hint_read;
    out.data_language_told = stored.data_language_told;
    out.last_rules_classic = stored.last_rules_classic;
    out.build_lists = stored.build_lists;
    out.save_dir = stored.save_dir;
    return out;
}

std::optional<ui::Bilingual> setting_lock(const Session& session, const ui::SettingRow& row, bool over_map) {
    if (session.in_game && is_rules_row(row)) {
        return rules_fixed_now(session, over_map);
    }
    if (row.key == kTextsKey && (!session.files || session.files->languages().size() < 2)) {
        return ui::Bilingual{"Your copy of the game has its texts in this language only.",
                             "Deine Kopie des Spiels hat ihre Texte nur in dieser Sprache."};
    }
    if (session.in_game && row.key == kGalaxyKey) {
        return ui::kGalaxyMade;
    }
    if (row.key == kReplayKey && !session.in_game && !session.replay.finished()) {
        return ui::Bilingual{"There is no game to watch: load one first.",
                             "Es gibt kein Spiel, das man ansehen könnte: Lade zuerst eines."};
    }
    if (row.topic == kBattleTopic && session.turn) {
        return ui::Bilingual{"Not while a turn is running. In a battle, change it in the battle's own options.",
                             "Nicht, während ein Spielzug läuft. Im Kampf änderst du es in den Optionen des Kampfs."};
    }
    return std::nullopt;
}

std::optional<ui::Bilingual> lock_by_setting(const ComfortSettings& values, const ui::SettingRow& row) {
    if (row.key == "fade_speed" && values.access.no_fades) {  // effective_comfort_settings
        return ui::Bilingual{"Not while \"No fades\" is on (page Accessibility): screens then change at once.",
                             "Nicht, solange \"Keine Überblendungen\" an ist (Seite Barrierefreiheit): Bildschirme "
                             "wechseln dann sofort."};
    }
    if (row.key == kRearKey && (values.speakers == Speakers::stereo || values.speakers == Speakers::headphones)) {
        return ui::Bilingual{"Not with two speakers or headphones.", "Nicht mit zwei Lautsprechern oder Kopfhörern."};
    }
    return picture_size_lock(values, row);
}

DataLanguage TextLanguages::of(DataLanguage chosen) const {
    return std::ranges::find(has, chosen) != has.end() ? chosen : automatic;
}

TextLanguages text_languages(const Session& session) {
    TextLanguages out;
    if (session.files) {
        content::DataFiles without_choice = *session.files;
        without_choice.choose_language(DataLanguage::automatic);
        out = {.automatic = without_choice.language(), .has = session.files->languages()};
    }
    return out;
}

std::optional<ui::Bilingual> names_lock(const TextLanguages& texts, const ComfortSettings& values,
                                        const ui::SettingRow& row) {
    if (row.key != "natural_names" || has_natural_names(texts.of(values.data_language))) {
        return std::nullopt;
    }
    return ui::Bilingual{
        "Only with German game texts: it changes the German names of three races. The chosen "
        "language has nothing to change.",
        "Nur mit deutschen Spieltexten: Es ändert die deutschen Namen von drei Völkern. In der "
        "gewählten Sprache gibt es nichts zu ändern."};
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_settings_page(Session& session, const SettingsHost& host,
                                                                      ui::SettingsPage page) {
    auto art = dialog_art(session);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    ComfortSettings shown = host.values ? host.values() : ComfortSettings{};
    shown.language = session.language;  // --language over the file
    // The window's own rows (#536) live as long as the page.
    std::shared_ptr<DisplayRows> display;
    if (host.display != nullptr) {
        display =
            std::make_shared<DisplayRows>(*host.display, host.start_is_set, host.display_chosen, shown.widescreen);
    }
    auto screen = std::make_unique<ui::SettingsScreen>(
        std::move(*art), std::move(shown), host.changed,
        ui::SettingsList{.title = ui::settings_page_info(page).title,
                         .rows = ui::page_rows(page, all_setting_rows(session, host, display.get()))});
    // Asked once, since it looks through the whole game: under an open page nothing opens or closes.
    const bool over_map = !host.over_map || host.over_map();
    screen->set_lock([&session, over_map, rules = setting_lock(session, ui::SettingRow{.key = kRulesKey}, over_map),
                      texts = text_languages(session), self = screen.get()](const ui::SettingRow& row) {
        if (row.key == kTipsKey && !self->values().tip_wait_all_told) {
            return std::optional{ui::Bilingual{"Every tip is still to come.", "Alle Tipps kommen noch."}};
        }
        if (is_rules_row(row)) {
            return rules;
        }
        if (const auto why = names_lock(texts, self->values(), row)) {
            return std::optional{*why};
        }
        const auto why = lock_by_setting(self->values(), row);
        return why ? why : setting_lock(session, row, over_map);
    });
    screen->set_note([&host, display](const ui::SettingRow& row) { return note_on(row, host, display.get()); });
    screen->set_remark([&host](const ui::SettingRow& row) { return remark_on(row, host); });
    const bool changes = std::ranges::any_of(screen->rows(), [](const ui::SettingRow& r) { return bool{r.refresh}; });
    if (display || host.picture != nullptr || changes) {
        screen->set_refresh([display, &host](ComfortSettings& values, std::vector<ui::SettingRow>& rows) {
            for (ui::SettingRow& row : rows) {
                if (row.refresh) {
                    row.choices = row.refresh();
                }
            }
            if (display) {
                if (host.values) {  // a dragged window can change it while the page is open (#2934)
                    values.widescreen = host.values().widescreen;
                }
                display->set_widescreen(values.widescreen);
                display->refresh(rows);
            }
            if (host.picture != nullptr) {
                host.picture->refresh(rows, values);
            }
        });
    }
    if (host.remember) {
        screen->set_cancel(host.remember());
    }
    screen->set_released(host.released, host.typed_defaults ? host.typed_defaults() : std::vector<std::string>{});
    screen->set_action_handler([&session, &host, self = screen.get()](std::string_view what) {
        return open_window(session, host, *self, what);
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_settings_menu(Session& session) {
    auto art = dialog_art(session);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    ui::SettingsList list{.title = {"Settings", "Einstellungen"}, .menu = true};
    for (const ui::SettingsPageInfo& page : ui::kSettingsPages) {
        list.rows.push_back(ui::action_row(page.name, page.title, page.about));
    }
    ComfortSettings shown;
    shown.language = session.language;
    auto screen = std::make_unique<ui::SettingsScreen>(std::move(*art), std::move(shown), nullptr, std::move(list));
    screen->set_refresh(
        [&session](ComfortSettings& v, std::vector<ui::SettingRow>&) { v.language = session.language; });
    screen->set_action_handler([&session](std::string_view what) {
        const auto page = ui::settings_page_named(what);
        return page && session.settings_page ? session.settings_page(*page) : ui::Transition::stay();
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_rules_of_settings(
    Session& session, ui::RulesPage page, std::function<void(const std::vector<std::string>&)> kept, bool over_map,
    std::function<void(const OwnRuleSets&)> kept_own, bool galaxy) {
    if (!session.assets) {
        return Unexpected<std::string>{"the rules window needs the game's pictures: no data folder is open"};
    }
    auto art = ui::load_console_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    const auto registry = sim::rule_option_registry();
    ShownRules rules = shown_rules(session);
    const std::optional<ui::Bilingual> fixed = session.in_game ? rules_fixed_now(session, over_map) : std::nullopt;
    if (session.in_game && !fixed) {
        const auto changed = std::make_shared<bool>(false);
        auto running = std::make_unique<ui::RulesScreen>(
            std::move(*art), registry, rules.mode, rules.on,
            [&session, changed, was = rules.on](const std::vector<std::string>& wanted) {
                if (sim::rule_changes(was, wanted).empty()) {
                    return ui::Transition::pop();
                }
                return ask_before_rules_change(session, wanted, changed);
            },
            session.language);
        running->set_running([changed] { return *changed; });
        if (session.sidecar) {
            running->set_newer(session.sidecar->newer_options);
            rules_seen(session);  // the window shows them this once; the next save knows that he has seen them
        }
        running->offer_own_sets([&session] { return &session.own_rules; }, false, std::move(kept_own));
        running->show_page(page);
        return std::unique_ptr<ui::Screen>{std::move(running)};
    }
    auto window = std::make_unique<ui::RulesScreen>(
        std::move(*art), registry, rules.mode, std::move(rules.on),
        [&session, registry, mode = rules.mode,
         kept = std::move(kept)](const std::vector<std::string>& chosen) -> ui::Transition {
            auto valid = sim::validate_rule_options(registry, mode, chosen);
            if (!valid) {
                OPENMOO2_LOG_WARN("app", "{}", valid.error());
                return ui::Transition::stay();
            }
            session.last_rules_remake = sim::remembered_form(registry, mode, *valid);
            if (kept) {
                kept(*session.last_rules_remake);  // the file waits for Accept on the page
            }
            return ui::Transition::pop();
        },
        session.language);
    if (session.in_game) {
        window->set_use(ui::RulesUse::reading);
        window->set_reading_note(*fixed);
    } else {
        window->set_use(ui::RulesUse::settings);
        window->offer_galaxy_settings();
        window->follow_dimensions(dimensions_of(session));
        window->set_newer(remembered_choice(session, sim::RuleMode::remake).newer);
    }
    window->offer_own_sets([&session] { return &session.own_rules; }, !session.in_game, std::move(kept_own));
    window->show_page(page);
    if (galaxy) {
        if (auto first = window->as_galaxy()) {
            return first;
        }
    }
    return std::unique_ptr<ui::Screen>{std::move(window)};
}

bool sets_up_new_game(const ui::ScreenStack& stack, const Session& session) {
    return stack.has("new-game-options") || (session.net_game != nullptr && !session.in_game);
}

}  // namespace openmoo2::app
