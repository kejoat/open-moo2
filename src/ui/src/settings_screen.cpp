// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/settings_screen.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

constexpr int kVolumeStep = 10;
constexpr std::int32_t kValueRight = 336;  // right edge of values and volume bars, from the panel's left
constexpr std::int32_t kScrollLeft = 344;
constexpr std::int32_t kTextDown = 4;  // from a line's top to its text
constexpr std::int32_t kRuleDown =
    kMetalFirstRow + static_cast<std::int32_t>(kSettingsLinesVisible) * kMetalRowPitch + 5;
constexpr std::int32_t kHelpDown = kRuleDown + 6;
constexpr std::int32_t kHelpLeft = 32;
constexpr std::int32_t kHelpWidth = 318;
constexpr std::int32_t kHelpPitch = 13;
constexpr std::size_t kHelpLines = 3;

// The values a setting with named choices steps through.
constexpr std::array<SettingChoice, 4> kFadeChoices{
    {{0, {"Off", "Aus"}}, {50, {"Slow", "Langsam"}}, {100, {"Normal", "Normal"}}, {200, {"Fast", "Schnell"}}}};
constexpr std::array<SettingChoice, 4> kAnimationChoices{{{50, {"Slow", "Langsam"}},
                                                          {100, {"Normal", "Normal"}},
                                                          {150, {"Fast", "Schnell"}},
                                                          {200, {"Faster", "Sehr schnell"}}}};
constexpr std::array<SettingChoice, kAutosaveSlotsMax> kSlotChoices{{{1, {"1", "1"}},
                                                                     {2, {"2", "2"}},
                                                                     {3, {"3", "3"}},
                                                                     {4, {"4", "4"}},
                                                                     {5, {"5", "5"}},
                                                                     {6, {"6", "6"}},
                                                                     {7, {"7", "7"}},
                                                                     {8, {"8", "8"}},
                                                                     {9, {"9", "9"}},
                                                                     {10, {"10", "10"}}}};
static_assert(kSlotChoices.front().value == kAutosaveSlotsMin && kSlotChoices.back().value == kAutosaveSlotsMax);
constexpr std::array<SettingChoice, 5> kLogKeepChoices{{{100, {"100", "100"}},
                                                        {200, {"200", "200"}},
                                                        {500, {"500", "500"}},
                                                        {1000, {"1000", "1000"}},
                                                        {2000, {"2000", "2000"}}}};
constexpr std::array<SettingChoice, 5> kRunLimitChoices{
    {{5, {"5", "5"}}, {10, {"10", "10"}}, {20, {"20", "20"}}, {50, {"50", "50"}}, {100, {"100", "100"}}}};
constexpr std::array<SettingChoice, 3> kWidescreenChoices{{{static_cast<int>(Widescreen::off), {"Off", "Aus"}},
                                                           {static_cast<int>(Widescreen::crisp), {"Crisp", "Scharf"}},
                                                           {static_cast<int>(Widescreen::fill), {"Fill", "Füllend"}}}};
constexpr std::array<SettingChoice, 2> kLanguageChoices{{{0, {"English", "English"}}, {1, {"Deutsch", "Deutsch"}}}};

// The texts of the dialog in the original's colours: orange labels, grey headings, green explanations.
constexpr TextLook kLabel{.font = 2,
                          .shade = {15, 5, 0},
                          .body = {63, 34, 0},
                          .outline = 4,
                          .shade_outline = formats::Vga6{15, 5, 0},
                          .hspace = 1};
constexpr TextLook kHeading{.font = 3, .shade = {22, 22, 25}, .body = {41, 41, 44}, .outline = 4};
constexpr TextLook kHelp{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};

constexpr std::array<SettingChoice, 4> kMonitorChoices{{{static_cast<int>(MonitorPreset::off), {"Off", "Aus"}},
                                                        {static_cast<int>(MonitorPreset::light), {"Light", "Leicht"}},
                                                        {static_cast<int>(MonitorPreset::strong), {"Strong", "Stark"}},
                                                        {static_cast<int>(MonitorPreset::own), {"Own", "Eigenes"}}}};

// The look of an old monitor (#307): the preset and its single values (changing one makes it the player's own).
void add_monitor_rows(std::vector<SettingRow>& rows) {
    constexpr auto kGroup = SettingGroup::monitor;
    rows.push_back(
        {kGroup,
         SettingKind::choice,
         {"Look", "Aussehen"},
         {"The picture as on an old monitor. Only what you see changes. It needs a graphics card.",
          "Das Bild wie auf einem alten Röhrenmonitor. Nur die Anzeige ändert sich. Braucht eine Grafikkarte."},
         [](const ComfortSettings& v) { return static_cast<int>(v.monitor.preset); },
         [](ComfortSettings& v, int preset) {
             v.monitor.preset = static_cast<MonitorPreset>(std::clamp(preset, 0, static_cast<int>(MonitorPreset::own)));
         },
         kMonitorChoices,
         {},
         "monitor"});
    const auto part = [&](Bilingual label, Bilingual help, int MonitorValues::* member) {
        rows.push_back({kGroup,
                        SettingKind::volume,
                        label,
                        help,
                        [member](const ComfortSettings& v) { return v.monitor.values().*member; },
                        [member](ComfortSettings& v, int percent) {
                            v.monitor.set(member, std::clamp(percent, kVolumeMin, kVolumeMax));
                        },
                        {},
                        {},
                        "monitor"});
    };
    part({"Scanlines", "Bildzeilen"},
         {"Dark gaps between the lines. They need a window at least twice as large as 640 x 480.",
          "Dunkle Lücken zwischen den Zeilen. Dafür muss das Fenster mindestens doppelt so groß wie 640 x 480 sein."},
         &MonitorValues::scanlines);
    part({"Colour stripes", "Farbstreifen"},
         {"The fine red, green and blue stripes of the screen. They need a window three times as large.",
          "Die feinen roten, grünen und blauen Streifen der Bildröhre. Dafür braucht es dreifache Fenstergröße."},
         &MonitorValues::stripes);
    part({"Glow", "Leuchten"},
         {"Bright parts of the picture bleed into what is around them.",
          "Helle Stellen des Bildes strahlen in ihre Umgebung aus."},
         &MonitorValues::glow);
    part({"Dark corners", "Dunkle Ecken"},
         {"The picture gets darker towards its edges and corners.",
          "Zu den Rändern und Ecken hin wird das Bild dunkler."},
         &MonitorValues::corners);
    part({"Curve", "Wölbung"},
         {"The picture bulges like the glass of a tube. The mouse follows what you see.",
          "Das Bild wölbt sich wie das Glas einer Bildröhre. Die Maus folgt dem, was du siehst."},
         &MonitorValues::curve);
}

// The kinds of colour blindness (#463); the player's own mix of switches is shown, but not offered.
constexpr std::array<SettingChoice, kColourSights.size() - 1> kSightChoices = [] {
    std::array<SettingChoice, kColourSights.size() - 1> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = {static_cast<int>(kColourSights[i].sight), {kColourSights[i].english, kColourSights[i].german}};
    }
    return out;
}();

// The accessibility rows: the one choice for colour blindness, then the single switches.
void add_access_rows(std::vector<SettingRow>& rows) {
    const ColourSightChoice& own = colour_sight_choice(ColourSight::own);
    rows.push_back({SettingGroup::access,
                    SettingKind::choice,
                    {kColourSightEnglish, kColourSightGerman},
                    {kColourSightHelpEnglish, kColourSightHelpGerman},
                    [](const ComfortSettings& v) { return static_cast<int>(v.access.sight); },
                    [](ComfortSettings& v, int sight) {
                        choose_colour_sight(v.access, static_cast<ColourSight>(
                                                          std::clamp(sight, 0, static_cast<int>(ColourSight::none))));
                    },
                    kSightChoices,
                    {},
                    {},
                    Bilingual{own.english, own.german}});
    for (const AccessFlag& f : kAccessFlags) {
        rows.push_back(switch_row(SettingGroup::access, {f.english, f.german}, {f.help_english, f.help_german},
                                  &ComfortSettings::access, f.member));
        rows.back().set = [member = f.member](ComfortSettings& v, int on) {
            v.access.*member = on != 0;
            fit_colour_sight(v.access);
        };
    }
}

// Every row of the settings window, group by group.
std::vector<SettingRow> make_rows() {
    using G = SettingGroup;
    constexpr auto kOverlays = &ComfortSettings::overlays;
    std::vector<SettingRow> rows;
    // clang-format off: a row is a label and its explanation
    rows.push_back(volume_row({"Music", "Musik"},
        {"How loud the music is. No segment lit = no music.",
         "Lautstärke der Musik. Kein Feld leuchtet = keine Musik."}, &ComfortSettings::music_volume));
    rows.push_back(volume_row({"Sound effects", "Effekte"},
        {"How loud clicks, weapons and other effects are.",
         "Lautstärke von Klicks, Waffen und anderen Effekten."}, &ComfortSettings::effects_volume));
    rows.push_back(volume_row({"Voices", "Sprachausgabe"},
        {"How loud the voices are in the videos and scenes that have them.",
         "Lautstärke der Stimmen in Videos und Szenen, die welche haben."}, &ComfortSettings::voice_volume));

    rows.push_back({G::display, SettingKind::choice, {"Widescreen", "Breitbild"},
        {"The picture uses the whole window. Crisp = whole pixels, wider and higher screens; Fill = larger, a little softer; Off = 4:3.",
         "Das Bild nutzt das ganze Fenster. Scharf = ganze Pixel, breitere und höhere Bildschirme; Füllend = größer, etwas weicher; Aus = 4:3."},
        [](const ComfortSettings& v) { return static_cast<int>(v.widescreen); },
        [](ComfortSettings& v, int mode) {
            v.widescreen = static_cast<Widescreen>(std::clamp(mode, 0, static_cast<int>(Widescreen::fill)));
        },
        kWidescreenChoices});
    rows.push_back(choice_row(G::display, {"Screen fades", "Überblendungen"},
        {"How fast one screen fades out and the next one fades in. Normal = as in the original.",
         "Wie schnell ein Bildschirm aus- und der nächste eingeblendet wird. Normal = wie im Original."},
        kFadeChoices, &ComfortSettings::fade_speed));
    rows.push_back(choice_row(G::display, {"Animations", "Animationen"},
        {"The pace of everything that moves or blinks on the screens. Normal = as in the original. Videos keep their "
         "own pace.",
         "Das Tempo von allem, was sich bewegt oder blinkt. Normal = wie im Original. Videos behalten ihr eigenes "
         "Tempo."},
        kAnimationChoices, &ComfortSettings::animation_speed));
    rows.push_back(switch_row(G::display, {"Enlarge videos", "Videos vergrößern"},
        {"The intro and the endings are as large as the window allows. Off = the size of the original.",
         "Intro und Endfilme sind so groß, wie das Fenster es zulässt. Aus = Größe wie im Original."},
        &ComfortSettings::video_letterbox));
    rows.push_back(switch_row(G::display, {"Skip the intro", "Intro überspringen"},
        {"The game starts with the main menu, without the videos before it.",
         "Das Spiel beginnt mit dem Hauptmenü, ohne die Videos davor."}, &ComfortSettings::skip_intro));

    add_monitor_rows(rows);

    add_access_rows(rows);

    rows.push_back(switch_row(G::overlays, {"Scanner range", "Scanreichweite"},
        {"Galaxy map: a ring shows how far your colonies can detect ships.",
         "Sternenkarte: Ein Ring zeigt, wie weit deine Kolonien Schiffe entdecken."},
        kOverlays, &OverlaySettings::scan_range));
    rows.push_back(switch_row(G::overlays, {"Colonies per star", "Kolonien je Stern"},
        {"Galaxy map: the number of your colonies and outposts beside every own star.",
         "Sternenkarte: die Zahl deiner Kolonien und Außenposten neben jedem eigenen Stern."},
        kOverlays, &OverlaySettings::colony_badges));
    rows.push_back(switch_row(G::overlays, {"Ships per fleet", "Schiffe je Flotte"},
        {"Galaxy map: the number of ships beside every own fleet.",
         "Sternenkarte: die Zahl der Schiffe neben jeder eigenen Flotte."},
        kOverlays, &OverlaySettings::fleet_ships));
    rows.push_back(switch_row(G::overlays, {"Arrival of fleets", "Ankunft der Flotten"},
        {"Galaxy map: the turns until your next fleet arrives, at the star it flies to.",
         "Sternenkarte: die Spielzüge bis zur Ankunft deiner nächsten Flotte, am Zielstern."},
        kOverlays, &OverlaySettings::arrivals));
    rows.push_back(switch_row(G::overlays, {"Growth in the colony list", "Wachstum in der Kolonieliste"},
        {"Colony list: population, its limit and its growth below the name of every colony.",
         "Kolonieliste: Bevölkerung, Grenze und Wachstum unter dem Namen jeder Kolonie."},
        kOverlays, &OverlaySettings::list_growth));
    for (const OverlayFlag& f : kMoreOverlayFlags) {
        rows.push_back(switch_row(G::overlays, {f.english, f.german}, {f.help_english, f.help_german}, kOverlays,
                                  f.member));
    }

    for (const ComfortFlag& f : kComfortFlags) {
        rows.push_back(switch_row(G::controls, {f.english, f.german}, {f.help_english, f.help_german},
                                  &ComfortSettings::comforts, f.member));
    }

    rows.push_back({G::controls, SettingKind::choice, {"Messages kept in the log", "Meldungen im Protokoll"},
        {"How many messages the message log keeps; the oldest are dropped.",
         "So viele Meldungen behält das Protokoll; die ältesten fallen weg."},
        [](const ComfortSettings& v) { return v.comforts.log_keep; },
        [](ComfortSettings& v, int keep) { v.comforts.log_keep = std::clamp(keep, kLogKeepMin, kLogKeepMax); },
        kLogKeepChoices});
    rows.push_back({G::controls, SettingKind::choice, {"Turns in one run", "Spielzüge je Durchlauf"},
        {"The most turns that run on after one another when you run turns.",
         "Die meisten Spielzüge, die beim Durchlauf nacheinander enden."},
        [](const ComfortSettings& v) { return v.comforts.run_limit; },
        [](ComfortSettings& v, int turns) { v.comforts.run_limit = std::clamp(turns, kRunLimitMin, kRunLimitMax); },
        kRunLimitChoices});

    rows.push_back({G::controls, SettingKind::action, {"Change the keys...", "Tasten ändern..."},
        {"Every action and its keys; click a key and press the new one.",
         "Jede Aktion mit ihren Tasten: eine Taste anklicken und die neue drücken."},
        [](const ComfortSettings&) { return 0; }, [](ComfortSettings&, int) {}, {}, "keys"});

    rows.push_back(switch_row(G::game, {"Save every turn", "Jeden Spielzug speichern"},
        {"Before every end of turn the game is saved in a slot of its own, beside the original's automatic save.",
         "Vor dem Ende jedes Spielzugs wird in einen eigenen Platz gespeichert, zusätzlich zum automatischen "
         "Spielstand des Originals."},
        &ComfortSettings::auto_save_every_turn));
    rows.push_back({G::game, SettingKind::choice, {"Auto-save files to keep", "Anzahl automatischer Spielstände"},
        {"How many turns \"Save every turn\" keeps; the oldest file is replaced.",
         "So viele Spielzüge hält \"Jeden Spielzug speichern\" zurück; der älteste Stand wird ersetzt."},
        [](const ComfortSettings& v) { return v.comforts.autosave_slots; },
        [](ComfortSettings& v, int slots) {
            v.comforts.autosave_slots = std::clamp(slots, kAutosaveSlotsMin, kAutosaveSlotsMax);
        },
        kSlotChoices});
    rows.push_back({G::game, SettingKind::action, {"Watch the game again...", "Spiel ansehen..."},
        {"Plays this game again from its first recorded turn, only to watch. Also the key V on the map.",
         "Spielt dieses Spiel ab dem ersten aufgezeichneten Zug noch einmal, nur zum Zusehen. Auch Taste V."},
        [](const ComfortSettings&) { return 0; }, [](ComfortSettings&, int) {}, {}, "replay"});
    rows.push_back({G::game, SettingKind::choice, {"Language", "Sprache"},
        {"The language of the screens OpenMOO2 adds. The texts of the game come from your game data.",
         "Die Sprache der Fenster, die OpenMOO2 hinzufügt. Die Texte des Spiels kommen aus deinen Spieldaten."},
        [](const ComfortSettings& v) { return v.language == Language::german ? 1 : 0; },
        [](ComfortSettings& v, int german) { v.language = german != 0 ? Language::german : Language::english; },
        kLanguageChoices});
    rows.push_back({G::game, SettingKind::action, {"Other copy of the game...", "Andere Kopie des Spiels..."},
        {"Imports another copy of your game. The running game is saved first; the program restarts afterwards.",
         "Liest eine andere Kopie deines Spiels ein. Das laufende Spiel wird vorher gespeichert, danach startet das "
         "Programm neu."},
        [](const ComfortSettings&) { return 0; }, [](ComfortSettings&, int) {}, {}, "import"});
    // clang-format on
    return rows;
}

}  // namespace

// ---- the table --------------------------------------------------------------------------------------------------

// The heading of a group.
Bilingual setting_group_title(SettingGroup group) noexcept {
    switch (group) {
        case SettingGroup::sound:
            return {"Sound", "Ton"};
        case SettingGroup::display:
            return {"Display", "Anzeige"};
        case SettingGroup::monitor:
            return {"Old monitor", "Alter Monitor"};
        case SettingGroup::access:
            return {"Accessibility", "Barrierefreiheit"};
        case SettingGroup::overlays:
            return {"Map and lists", "Karte und Listen"};
        case SettingGroup::controls:
            return {"Controls", "Bedienung"};
        case SettingGroup::game:
            return {"Game", "Spiel"};
    }
    return {};
}

// A row for an on/off flag, a volume, or a choice among values.
SettingRow switch_row(SettingGroup group, Bilingual label, Bilingual help, bool ComfortSettings::* flag) {
    return {group,
            SettingKind::on_off,
            label,
            help,
            [=](const ComfortSettings& v) { return v.*flag ? 1 : 0; },
            [=](ComfortSettings& v, int on) { v.*flag = on != 0; }};
}

SettingRow volume_row(Bilingual label, Bilingual help, int ComfortSettings::* percent) {
    return {SettingGroup::sound,
            SettingKind::volume,
            label,
            help,
            [=](const ComfortSettings& v) { return v.*percent; },
            [=](ComfortSettings& v, int value) { v.*percent = std::clamp(value, kVolumeMin, kVolumeMax); }};
}

SettingRow choice_row(SettingGroup group, Bilingual label, Bilingual help, std::span<const SettingChoice> choices,
                      int ComfortSettings::* value) {
    return {group,
            SettingKind::choice,
            label,
            help,
            [=](const ComfortSettings& v) { return v.*value; },
            [=](ComfortSettings& v, int wanted) { v.*value = wanted; },
            choices};
}

const std::vector<SettingRow>& settings_rows() {
    static const std::vector<SettingRow> rows = make_rows();
    return rows;
}

// Changes the row's value by one step: direction -1, 1, or 0 for the click (toggle, or round the choices).
bool step_setting(ComfortSettings& values, const SettingRow& row, int direction) {
    const int now = row.get(values);
    int next = now;
    switch (row.kind) {
        case SettingKind::action:
            break;  // nothing to step: the screen acts on a click
        case SettingKind::on_off:
            next = direction == 0 ? 1 - now : (direction > 0 ? 1 : 0);
            break;
        case SettingKind::volume:
            if (direction > 0) {
                next = (now / kVolumeStep + 1) * kVolumeStep;
            } else if (direction < 0) {
                next = ((now + kVolumeStep - 1) / kVolumeStep - 1) * kVolumeStep;
            }
            next = std::clamp(next, kVolumeMin, kVolumeMax);
            break;
        case SettingKind::choice: {
            // The choices are listed in rising order.
            const auto above = std::find_if(row.choices.begin(), row.choices.end(),
                                            [&](const SettingChoice& c) { return c.value > now; });
            if (direction >= 0) {
                if (above != row.choices.end()) {
                    next = above->value;
                } else if (direction == 0 && !row.choices.empty()) {
                    next = row.choices.front().value;
                }
            } else {
                for (const SettingChoice& c : row.choices) {
                    if (c.value < now) {
                        next = c.value;
                    }
                }
            }
            break;
        }
    }
    if (next == now) {
        return false;
    }
    row.set(values, next);
    OPENMOO2_LOG_DEBUG("ui", "settings: '{}' changed from {} to {}", row.label.en, now, next);
    return true;
}

// The label of the choice nearest to the current value, or the row's label for any other value.
Bilingual setting_choice_label(const ComfortSettings& values, const SettingRow& row) {
    const int now = row.get(values);
    const auto best =
        std::min_element(row.choices.begin(), row.choices.end(), [&](const SettingChoice& a, const SettingChoice& b) {
            return std::abs(a.value - now) < std::abs(b.value - now);
        });
    if (best != row.choices.end() && best->value != now && row.other) {
        return *row.other;
    }
    return best == row.choices.end() ? Bilingual{} : best->label;
}

// A heading before the first row of every group.
std::vector<SettingsLine> settings_lines(std::span<const SettingRow> rows) {
    std::vector<SettingsLine> lines;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (i == 0 || rows[i].group != rows[i - 1].group) {
            lines.push_back({rows[i].group, i});
        }
        lines.push_back({std::nullopt, i});
    }
    return lines;
}

// ---- layout -----------------------------------------------------------------------------------------------------

// Fields of the window: a line, its volume bar, the two buttons, the scroll bar.
render::Rect settings_line_rect(std::size_t visible_line) noexcept {
    const render::Rect list = kSettingsPanel.list();
    return {list.x, kSettingsPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(visible_line) * kMetalRowPitch,
            kSettingsPanel.at.x + kScrollLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect settings_volume_rect(std::size_t visible_line) noexcept {
    const render::Rect line = settings_line_rect(visible_line);
    return {kSettingsPanel.at.x + kValueRight - kVolumeBarSize.w, line.y + 3, kVolumeBarSize.w, kVolumeBarSize.h};
}

render::Rect settings_button_rect(std::size_t index) noexcept {
    return kSettingsPanel.button(index == 0 ? 118 : 267, 120);
}

render::Rect settings_scroll_rect() noexcept {
    const render::Rect list = kSettingsPanel.list();
    return {kSettingsPanel.at.x + kScrollLeft, list.y + 2, kScrollBarWidth,
            kRuleDown - 2 - (list.y - kSettingsPanel.at.y)};
}

// ---- the screen -------------------------------------------------------------------------------------------------

// The settings window; `handler` gets every change, and once more on closing.
SettingsScreen::SettingsScreen(std::shared_ptr<const MetalArt> art, ComfortSettings initial, SettingsHandler handler,
                               std::span<const SettingRow> rows)
    : art_(std::move(art)),
      values_(std::move(initial)),
      handler_(std::move(handler)),
      rows_(rows),
      lines_(settings_lines(rows)),
      scroller_(settings_scroll_rect(), kSettingsLinesVisible),
      buttons_({settings_button_rect(0), settings_button_rect(1)}) {
    scroller_.set_total(lines_.size());
    OPENMOO2_LOG_DEBUG("ui", "settings: opened with {} rows", rows_.size());
    buttons_.enable(0, !(defaults() == values_));
}

// Default values, keeping what is the player's work or belongs elsewhere.
ComfortSettings SettingsScreen::defaults() const {
    ComfortSettings d = default_comfort_settings();
    d.language = values_.language;
    d.language_chosen = values_.language_chosen;
    d.last_rules_classic = values_.last_rules_classic;
    d.last_rules_remake = values_.last_rules_remake;
    d.build_lists = values_.build_lists;            // the player's work, not a value to reset
    d.tutorial_offered = values_.tutorial_offered;  // a first start stays answered
    d.tutorial_step = values_.tutorial_step;        // progress is not a setting
    d.save_dir = values_.save_dir;                  // else the player's saves would seem to be gone
    d.game = values_.game;                          // those belong to the GAME menu's own page
    return d;
}

// Tells the app of a changed value.
void SettingsScreen::changed() {
    buttons_.enable(0, !(defaults() == values_));
    if (handler_) {
        OPENMOO2_LOG_DEBUG("ui", "settings: values changed");
        handler_(values_, false);
    }
}

void SettingsScreen::restore_defaults() {
    OPENMOO2_LOG_DEBUG("ui", "settings: defaults restored");
    values_ = defaults();
    changed();
}

// The app may say more about a row than its own help text.
Bilingual SettingsScreen::explanation(std::size_t row) const {
    if (note_) {
        if (const auto said = note_(rows_[row])) {
            return *said;
        }
    }
    return rows_[row].help;
}

// Closes and tells the app for the last time.
Transition SettingsScreen::close() {
    OPENMOO2_LOG_DEBUG("ui", "settings: closed");
    if (handler_) {
        handler_(values_, true);
    }
    return Transition::pop();
}

// The line, visible line or setting row under a place.
const SettingsLine* SettingsScreen::line_at(std::size_t visible_line) const noexcept {
    const std::size_t i = scroller_.first() + visible_line;
    return visible_line < kSettingsLinesVisible && i < lines_.size() ? &lines_[i] : nullptr;
}

std::optional<std::size_t> SettingsScreen::visible_line(render::Point at) const noexcept {
    for (std::size_t v = 0; v < kSettingsLinesVisible; ++v) {
        if (settings_line_rect(v).contains(at)) {
            return v;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> SettingsScreen::row_at(render::Point at) const noexcept {
    const auto v = visible_line(at);
    const SettingsLine* line = v ? line_at(*v) : nullptr;
    return line != nullptr && !line->heading ? std::optional{line->row} : std::nullopt;
}

// Volume from the pointer's place on the bar.
void SettingsScreen::set_volume(std::size_t row, std::int32_t pointer_x) {
    const render::Rect bar = settings_volume_rect(0);
    // Every segment stands for 10 %; left of the first one is silence.
    const int value =
        pointer_x < bar.x ? 0 : std::min(kVolumeMax, ((pointer_x - bar.x) * 10 / bar.w + 1) * kVolumeStep);
    if (rows_[row].get(values_) != value) {
        rows_[row].set(values_, value);
        OPENMOO2_LOG_DEBUG("ui", "settings: '{}' set to {}", rows_[row].label.en, value);
        changed();
    }
}

// Arrow keys move the marked row and keep it visible.
void SettingsScreen::move_focus(int direction) {
    if (rows_.empty()) {
        return;
    }
    const auto last = static_cast<int>(rows_.size()) - 1;
    const int next = focus_ ? std::clamp(static_cast<int>(*focus_) + direction, 0, last) : (direction > 0 ? 0 : last);
    focus_ = static_cast<std::size_t>(next);
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        if (!lines_[i].heading && lines_[i].row == *focus_) {
            if (i > 0 && lines_[i - 1].heading) {
                scroller_.show(i - 1);  // with the heading above it
            }
            scroller_.show(i);
        }
    }
}

// A row that does something on a click.
Transition SettingsScreen::act(std::size_t row) {
    if (!action_) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "settings: action '{}' asked", rows_[row].action);
    return action_(rows_[row].action);
}

// Keys.
Transition SettingsScreen::key(const InputEvent& e) {
    const auto step = [&](int direction) {
        if (focus_ && step_setting(values_, rows_[*focus_], direction)) {
            changed();
        }
    };
    constexpr auto kPage = static_cast<std::int32_t>(kSettingsLinesVisible) - 1;
    switch (e.key) {
        case Key::escape:
        case Key::enter:
            return close();
        case Key::function:
            return e.number == 10 ? close() : Transition::stay();
        case Key::up:
            move_focus(-1);
            break;
        case Key::down:
            move_focus(1);
            break;
        case Key::left:
            step(-1);
            break;
        case Key::right:
            step(1);
            break;
        case Key::space:
            if (focus_ && rows_[*focus_].kind == SettingKind::action) {
                return act(*focus_);
            }
            step(0);
            break;
        case Key::page_up:
            scroller_.scroll_by(-kPage);
            break;
        case Key::page_down:
            scroller_.scroll_by(kPage);
            break;
        case Key::home:
            scroller_.scroll_to(0);
            break;
        case Key::end:
            scroller_.scroll_to(lines_.size());
            break;
        default:
            break;
    }
    return Transition::stay();
}

// Mouse and keys of the window.
Transition SettingsScreen::handle(const InputEvent& e) {
    if (refresh_) {
        refresh_();
    }
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    if (volume_drag_) {
        if (e.type == InputEvent::Type::mouse_move) {
            set_volume(*volume_drag_, e.pos.x);
            return Transition::stay();
        }
        if (e.type == InputEvent::Type::mouse_up) {
            volume_drag_.reset();
            return Transition::stay();
        }
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        if (*clicked == 1) {
            return close();
        }
        restore_defaults();
        return Transition::stay();
    }
    if (button_held || buttons_.active()) {
        return Transition::stay();
    }
    if (scroller_.handle(e)) {
        if (e.type == InputEvent::Type::mouse_wheel) {
            focus_ = row_at(e.pos);  // another row is under the pointer now
        }
        return Transition::stay();
    }
    // Over a row.
    const auto row = row_at(e.pos);
    if (e.type == InputEvent::Type::mouse_move) {
        if (row) {
            focus_ = row;
        }
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        if (!row) {
            return close();
        }
        if (art_ && art_->help) {
            const SettingRow& r = rows_[*row];
            OPENMOO2_LOG_DEBUG("ui", "settings: help box of row {}", *row);
            return Transition::push(
                std::make_unique<HelpBoxScreen>(art_->help, std::string{r.label.in(values_.language)},
                                                std::string{explanation(*row).in(values_.language)}));
        }
        return Transition::stay();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (!kSettingsPanel.rect().contains(e.pos)) {
        return close();  // a click beside the dialog leaves it, as in the original's menu
    }
    if (row) {
        focus_ = row;
        if (rows_[*row].kind == SettingKind::volume) {
            if (e.pos.x >= settings_volume_rect(0).x - 8) {
                volume_drag_ = row;
                set_volume(*row, e.pos.x);
            }
        } else if (rows_[*row].kind == SettingKind::action) {
            return act(*row);
        } else if (step_setting(values_, rows_[*row], 0)) {
            changed();
        }
    }
    return Transition::stay();
}

// A volume bar takes the press itself.
std::vector<HeldButton> SettingsScreen::held_buttons() const {
    std::vector<HeldButton> out = held_list(buttons_, scroller_);
    // A volume's segments follow the button, so they see the press; the other rows count where it is let go.
    const HeldButton rest = out.back();
    out.pop_back();
    for (std::size_t v = 0; v < kSettingsLinesVisible; ++v) {
        const SettingsLine* line = line_at(v);
        if (line != nullptr && !line->heading && rows_[line->row].kind == SettingKind::volume) {
            const render::Rect bar = settings_volume_rect(v);
            const render::Rect row = settings_line_rect(v);
            out.push_back({.field = {bar.x - 8, row.y, row.x + row.w - bar.x + 8, row.h}, .own = true});
        }
    }
    out.push_back(rest);
    return out;
}

ClickSound SettingsScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    const bool scrolls = scroller_.scrolls() && scroller_.bar().contains(at);
    return scrolls || row_at(at) || !kSettingsPanel.rect().contains(at) ? ClickSound::field : ClickSound::none;
}

// The dialog: rows, scroll bar, the marked row's help and the two buttons.
void SettingsScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    if (refresh_) {
        refresh_();
    }
    surface.clear_clip();
    const MetalArt& art = *art_;
    const Language lang = values_.language;
    NativePainter painter(surface, art.palette, art.fonts.get());
    const MetalPanel& panel = kSettingsPanel;
    constexpr Bilingual kTitle{"OpenMOO2 settings", "OpenMOO2-Einstellungen"};
    draw_metal_panel(painter, art, panel, kTitle.in(lang), kRuleDown - (panel.list().y - panel.at.y));
    draw_metal_rule(painter, art, panel, panel.at.y + kRuleDown);

    for (std::size_t v = 0; v < kSettingsLinesVisible; ++v) {
        const SettingsLine* line = line_at(v);
        if (line == nullptr) {
            break;
        }
        const render::Rect r = settings_line_rect(v);
        const render::Point text_at{panel.at.x + kMetalLabelX, r.y + kTextDown};
        if (line->heading) {
            painter.text(kHeading, {text_at.x, r.y + 4}, setting_group_title(*line->heading).in(lang));
            continue;
        }
        const SettingRow& row = rows_[line->row];
        painter.text(kLabel, text_at, row.label.in(lang));
        switch (row.kind) {
            case SettingKind::on_off:
                draw_switch(painter, art, panel, r.y, row.get(values_) != 0);
                break;
            case SettingKind::volume: {
                const render::Rect bar = settings_volume_rect(v);
                draw_volume_bar(painter, art, {bar.x, bar.y}, row.get(values_));
                break;
            }
            case SettingKind::choice:
                painter.text(kLabel, {panel.at.x + kValueRight, text_at.y}, setting_choice_label(values_, row).in(lang),
                             TextPlace::right);
                break;
            case SettingKind::action:
                break;  // only the label: a click does it
        }
    }
    draw_scroll_bar(surface, art.scroll, scroller_);

    {
        constexpr Bilingual kHint{"Point at a setting to read what it does.",
                                  "Zeige auf eine Einstellung, um zu lesen, was sie bewirkt."};
        const auto lines = painter.wrap(kHelp, (focus_ ? explanation(*focus_) : kHint).in(lang), kHelpWidth);
        for (std::size_t i = 0; i < lines.size() && i < kHelpLines; ++i) {
            painter.line(kHelp,
                         {panel.at.x + kHelpLeft, panel.at.y + kHelpDown + static_cast<std::int32_t>(i) * kHelpPitch},
                         lines[i]);
        }
    }

    constexpr std::array<Bilingual, 2> kButtons{{{"Defaults", "Standard"}, {"Accept", "Annehmen"}}};
    for (std::size_t i = 0; i < kButtons.size(); ++i) {
        draw_socket(painter, art, buttons_.rect(i));
        draw_button(painter, art.button, buttons_.rect(i), kButtons[i].in(lang), buttons_.held() == i,
                    buttons_.enabled(i));
    }
}

}  // namespace openmoo2::ui
