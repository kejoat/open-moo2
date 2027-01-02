// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/settings_rows.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/setting_places.hpp"

namespace openmoo2::ui {
namespace {

constexpr int kVolumeStep = 10;

// The values a setting with named choices steps through.
constexpr std::array<SettingChoice, 4> kFadeChoices{
    {{0, {"Off", "Aus"}}, {50, {"Slow", "Langsam"}}, {100, {"Normal", "Normal"}}, {200, {"Fast", "Schnell"}}}};
constexpr std::array<SettingChoice, 4> kAnimationChoices{{{50, {"Slow", "Langsam"}},
                                                          {100, {"Normal", "Normal"}},
                                                          {150, {"Fast", "Schnell"}},
                                                          {200, {"Faster", "Sehr schnell"}}}};
constexpr std::array<SettingChoice, 6> kPointerSizes{{{50, {"50%", "50 %"}},
                                                      {75, {"75%", "75 %"}},
                                                      {100, {"100%", "100 %"}},
                                                      {125, {"125%", "125 %"}},
                                                      {150, {"150%", "150 %"}},
                                                      {200, {"200%", "200 %"}}}};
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
constexpr std::array<SettingChoice, kWidescreenCount> kWidescreenChoices{
    {{static_cast<int>(Widescreen::off), {"Off", "Aus"}},
     {static_cast<int>(Widescreen::crisp), {"Crisp", "Scharf"}},
     {static_cast<int>(Widescreen::fill), {"Fill", "Füllend"}},
     {static_cast<int>(Widescreen::shape_16_9), {"16:9", "16:9"}},
     {static_cast<int>(Widescreen::shape_21_9), {"21:9", "21:9"}},
     {static_cast<int>(Widescreen::shape_32_9), {"32:9", "32:9"}}}};
constexpr std::array<SettingChoice, 3> kPointerMotions{
    {{static_cast<int>(PointerMotion::as_others), {"As other animations", "Wie die Animationen"}},
     {static_cast<int>(PointerMotion::always), {"Always", "Immer"}},
     {static_cast<int>(PointerMotion::never), {"Never", "Nie"}}}};
constexpr std::array<SettingChoice, 2> kMusicChoices{
    {{static_cast<int>(MusicChoice::original), {"As in the original", "Wie im Original"}},
     {static_cast<int>(MusicChoice::all), {"All, mixed", "Alle, gemischt"}}}};
// app/settings_host.cpp leaves away the last ones where the device has fewer speakers (#1879).
constexpr std::array<SettingChoice, 5> kSpeakerChoices{
    {{static_cast<int>(Speakers::automatic), {"As the device", "Wie das Gerät"}},
     {static_cast<int>(Speakers::stereo), {"Two speakers", "Zwei Lautsprecher"}},
     {static_cast<int>(Speakers::headphones), {"Headphones", "Kopfhörer"}},
     {static_cast<int>(Speakers::surround_51), {"5.1", "5.1"}},
     {static_cast<int>(Speakers::surround_71), {"7.1", "7.1"}}}};
constexpr std::array<SettingChoice, 3> kRoomChoices{{{static_cast<int>(RoomSound::off), {"Off", "Aus"}},
                                                     {static_cast<int>(RoomSound::subtle), {"Subtle", "Dezent"}},
                                                     {static_cast<int>(RoomSound::full), {"Full", "Voll"}}}};
constexpr std::array<SettingChoice, 2> kLanguageChoices{{{0, {"English", "English"}}, {1, {"Deutsch", "Deutsch"}}}};

constexpr std::array<SettingChoice, 4> kMonitorChoices{{{static_cast<int>(MonitorPreset::off), {"Off", "Aus"}},
                                                        {static_cast<int>(MonitorPreset::light), {"Light", "Leicht"}},
                                                        {static_cast<int>(MonitorPreset::strong), {"Strong", "Stark"}},
                                                        {static_cast<int>(MonitorPreset::own), {"Custom", "Eigenes"}}}};

// The look of an old monitor (#307): the preset and its single values (changing one makes it the player's own).
void add_monitor_rows(std::vector<SettingRow>& rows) {
    rows.push_back(
        {"monitor_look",
         SettingKind::choice,
         {"Look", "Aussehen"},
         {"The picture as on an old monitor. Only what you see changes. It needs a graphics card.",
          "Das Bild wie auf einem alten Röhrenmonitor. Nur die Anzeige ändert sich. Braucht eine Grafikkarte."},
         [](const ComfortSettings& v) { return static_cast<int>(v.monitor.preset); },
         [](ComfortSettings& v, int preset) {
             v.monitor.preset = static_cast<MonitorPreset>(std::clamp(preset, 0, static_cast<int>(MonitorPreset::own)));
         },
         kMonitorChoices,
         "monitor",
         {},
         [](ComfortSettings& v) { v.monitor = {}; }});
    const auto part = [&](std::string_view key, Bilingual label, Bilingual help, int MonitorValues::* member) {
        rows.push_back({key,
                        SettingKind::volume,
                        label,
                        help,
                        [member](const ComfortSettings& v) { return v.monitor.values().*member; },
                        [member](ComfortSettings& v, int percent) {
                            v.monitor.set(member, std::clamp(percent, kVolumeMin, kVolumeMax));
                        },
                        {},
                        "monitor",
                        {},
                        std::function<void(ComfortSettings&)>{}});  // the row "Look" sets all of them back
    };
    part("monitor_scanlines", {"Scanlines", "Bildzeilen"},
         {"Dark gaps between the lines. They need a window at least twice as large as 640 x 480.",
          "Dunkle Lücken zwischen den Zeilen. Dafür muss das Fenster mindestens doppelt so groß wie 640 x 480 sein."},
         &MonitorValues::scanlines);
    part("monitor_stripes", {"Colour stripes", "Farbstreifen"},
         {"The fine red, green and blue stripes of the screen. They need a window three times as large.",
          "Die feinen roten, grünen und blauen Streifen der Bildröhre. Dafür braucht es dreifache Fenstergröße."},
         &MonitorValues::stripes);
    part("monitor_glow", {"Glow", "Leuchten"},
         {"Bright parts of the picture bleed into what is around them.",
          "Helle Stellen des Bildes strahlen in ihre Umgebung aus."},
         &MonitorValues::glow);
    part("monitor_corners", {"Dark corners", "Dunkle Ecken"},
         {"The picture gets darker towards its edges and corners.",
          "Zu den Rändern und Ecken hin wird das Bild dunkler."},
         &MonitorValues::corners);
    part("monitor_curve", {"Curve", "Wölbung"},
         {"The picture bulges like the glass of a tube. The mouse follows what you see.",
          "Das Bild wölbt sich wie das Glas einer Bildröhre. Die Maus folgt dem, was du siehst."},
         &MonitorValues::curve);
    part("monitor_tone", {"Colour tone", "Farbton"},
         {"The colours get a little cooler and more neutral, most of all white and grey.",
          "Die Farben werden etwas kühler und neutraler, vor allem Weiß und Grau."},
         &MonitorValues::tone);
}

// The kinds of colour blindness (#463); the player's own mix of switches is shown, but not offered.
constexpr std::array<SettingChoice, kColourSights.size() - 1> kSightChoices = [] {
    std::array<SettingChoice, kColourSights.size() - 1> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = {static_cast<int>(kColourSights[i].sight), {kColourSights[i].english, kColourSights[i].german}};
    }
    return out;
}();

// The styles of the areas on the galaxy map (#698).
constexpr std::array<SettingChoice, kMapAreaStyles.size()> kAreaChoices = [] {
    std::array<SettingChoice, kMapAreaStyles.size()> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = {static_cast<int>(kMapAreaStyles[i].style), {kMapAreaStyles[i].english, kMapAreaStyles[i].german}};
    }
    return out;
}();

// What the encyclopedia hides (#2418).
constexpr std::array<SettingChoice, kBookHides.size()> kBookHideChoices = [] {
    std::array<SettingChoice, kBookHides.size()> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = {static_cast<int>(kBookHides[i].hide), {kBookHides[i].english, kBookHides[i].german}};
    }
    return out;
}();

// The accessibility rows: the one choice for colour blindness, then the single switches.
void add_access_rows(std::vector<SettingRow>& rows) {
    const ColourSightChoice& own = colour_sight_choice(ColourSight::own);
    rows.push_back({"access_colour_sight",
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
                    Bilingual{own.english, own.german}});
    for (const AccessFlag& f : kAccessFlags) {
        rows.push_back(switch_row(f.key, {f.english, f.german}, {f.help_english, f.help_german},
                                  &ComfortSettings::access, f.member));
        rows.back().set = [member = f.member](ComfortSettings& v, int on) {
            v.access.*member = on != 0;
            fit_colour_sight(v.access);
        };
    }
}

// The switches of the original's own settings page (docs/re/game-menu.md), which the Remake has on its pages.
struct OwnTexts {
    std::string_view key;
    Bilingual label;
    Bilingual help;
};
constexpr std::array<OwnTexts, kGameOptionCount - 2> kGameOptionTexts{{
    // clang-format off: a row is a label and its explanation
    {"game_animations", {"Animated scenes", "Bewegte Szenen"},
        {"The game menu slides in; landings, audiences, the council and the news move. Off = still pictures.",
         "Das Spielmenü gleitet herein; Landungen, Audienzen, Rat und Nachrichten bewegen sich. Aus = Standbilder."}},
    {"game_expanding_help", {"Boxes grow when they open", "Fenster wachsen beim Öffnen"},
        {"The box of a star and the fleet box grow out of the place you clicked.",
         "Das Fenster eines Sterns und das einer Flotte wachsen aus der angeklickten Stelle heraus."}},
    {"game_auto_save", {"Save every fourth turn", "Jeden vierten Spielzug speichern"},
        {"Before the end of every fourth turn the game is saved to slot 10.",
         "Vor dem Ende jedes vierten Spielzugs wird auf Platz 10 gespeichert."}},
    {"game_turn_wait", {"Wait after every turn", "Nach jedem Spielzug warten"},
        {"After every turn the game waits for you. Off = turns in which nothing happens follow each other by themselves.",
         "Nach jedem Spielzug wartet das Spiel auf dich. Aus = Spielzüge, in denen nichts geschieht, folgen von selbst aufeinander."}},
    {"game_drop_endless_items", {"Endless items leave the build queue", "Endlose Aufträge fallen aus der Bauliste"},
        {"Trade goods, housing and repeats that stand before something else leave the build queue when you accept it. Off = you are asked.",
         "Handelswaren, Wohnungsbau und Wiederholungen, die vor etwas anderem stehen, fallen weg, wenn du die Bauliste annimmst. Aus = du wirst gefragt."}},
    {"game_auto_select_ships", {"A fleet opens with its ships chosen", "Flotte öffnet mit gewählten Schiffen"},
        {"All ships of a fleet are chosen when its box opens, so a click on a star sends them.",
         "Beim Öffnen einer Flotte sind alle Schiffe gewählt; ein Klick auf einen Stern schickt sie los."}},
    {"game_auto_select_colony", {"A click on a star opens the colony", "Klick auf Stern öffnet Kolonie"},
        {"A click on a star with a colony of yours opens the colony at once, without the star's box.",
         "Ein Klick auf einen Stern mit eigener Kolonie öffnet sie sofort, ohne das Fenster des Sterns."}},
    {"game_relocation_lines", {"Where new ships go", "Wohin neue Schiffe fliegen"},
        {"Lines from the stars that send their new ships elsewhere.",
         "Linien von den Sternen, die ihre neuen Schiffe woandershin schicken."}},
    {"game_turn_summary", {"Turn summary", "Übersicht nach dem Spielzug"},
        {"After the end of a turn a window lists what has happened in your empire.",
         "Nach dem Ende eines Spielzugs zeigt ein Fenster, was in deinem Reich geschehen ist."}},
    {"game_serious_reports", {"Summary for serious messages only", "Übersicht nur bei Wichtigem"},
        {"The turn summary opens for serious messages only; after other turns the game goes on without it.",
         "Die Übersicht öffnet sich nur bei wichtigen Meldungen; nach anderen Spielzügen geht es ohne sie weiter."}},
    {"game_event_news", {"Events as news", "Ereignisse als Nachrichten"},
        {"Random events come as news from the studio. Off = only a text box.",
         "Zufallsereignisse kommen als Nachrichten aus dem Studio. Aus = nur ein Textfenster."}},
    // clang-format on
}};

// The switches of a battle's own options panel; the battle shows and changes the same values.
constexpr std::array<OwnTexts, kBattleSwitchFields.size()> kBattleSwitchTexts{{
    // clang-format off
    {"battle_fast", {"Fast animations", "Schnelle Animationen"},
        {"Tactical battles run faster. Half = only half as much faster.",
         "Taktische Kämpfe laufen schneller. Halb = nur halb so viel schneller."}},
    {"battle_moves", {"Where a ship can move", "Wohin ein Schiff kann"},
        {"Shows the places the ship whose turn it is can reach.",
         "Zeigt die Felder, die das Schiff am Zug erreichen kann."}},
    {"battle_missile_warning", {"Stop before a missile hits", "Halt vor einem Raketentreffer"},
        {"A ship you steer stops before a missile hits it.",
         "Ein Schiff, das du lenkst, hält an, bevor eine Rakete es trifft."}},
    {"battle_shields", {"Shield sides", "Schildseiten"},
        {"Shows how strong the shields of the ships are at each side.",
         "Zeigt, wie stark die Schilde der Schiffe an jeder Seite sind."}},
    {"battle_grid", {"Grid", "Gitter"},
        {"Shows the grid of the battlefield.", "Zeigt das Gitter des Kampffelds."}},
    // clang-format on
}};

// The pace of a battle's animations: the original's switch and a place between (#2427).
constexpr int kPaceOff = 0, kPaceHalf = 1, kPaceFast = 2;
constexpr std::array<SettingChoice, 3> kPaceChoices{
    {{kPaceOff, {"Off", "Aus"}}, {kPaceHalf, {"Half", "Halb"}}, {kPaceFast, {"On", "An"}}}};
SettingRow pace_row(const OwnTexts& t) {
    return {t.key,
            SettingKind::choice,
            t.label,
            t.help,
            [](const ComfortSettings& v) {
                return v.game.battle.fast ? kPaceFast : v.game.battle.half_fast ? kPaceHalf : kPaceOff;
            },
            [](ComfortSettings& v, int pace) {
                v.game.battle.fast = pace == kPaceFast;
                v.game.battle.half_fast = pace == kPaceHalf;
            },
            kPaceChoices,
            "battle-switch"};
}

// The original's own switches: those of its settings page, then those of a battle.
void add_original_rows(std::vector<SettingRow>& rows) {
    for (const OwnTexts& t : kGameOptionTexts) {
        const auto field = std::ranges::find(kGameOptionFields, t.key, &GameOptionField::key);
        rows.push_back(switch_row(t.key, t.label, t.help, &ComfortSettings::game, field->field));
    }
    for (const OwnTexts& t : kBattleSwitchTexts) {
        const auto field = std::ranges::find(kBattleSwitchFields, t.key, &BattleSwitchField::key);
        if (field->field == &BattleSwitches::fast) {
            rows.push_back(pace_row(t));
            continue;
        }
        rows.push_back({t.key,
                        SettingKind::on_off,
                        t.label,
                        t.help,
                        [m = field->field](const ComfortSettings& v) { return v.game.battle.*m ? 1 : 0; },
                        [m = field->field](ComfortSettings& v, int on) { v.game.battle.*m = on != 0; },
                        {},
                        "battle-switch"});
    }
}

// A volume that is that of the effects as long as the player has set none (#1873): its bar moves with theirs.
SettingRow beside_effects_row(std::string_view key, Bilingual label, Bilingual help, int ComfortSettings::* percent) {
    SettingRow row = volume_row(key, label, help, percent);
    row.get = [=](const ComfortSettings& v) {
        return volume_beside_effects(v.*percent, volume_in_use(v.effects_volume, false));
    };
    row.reset = [=](ComfortSettings& v) { v.*percent = kVolumeAuto; };
    return row;
}

// Every row; the pages sort them.
std::vector<SettingRow> make_rows() {
    constexpr auto kOverlays = &ComfortSettings::overlays;
    const std::function<void(ComfortSettings&)> stays{};  // "Defaults" leaves these alone
    std::vector<SettingRow> rows;
    // clang-format off: a row is a label and its explanation
    rows.push_back(volume_row("master_volume", {"Everything", "Gesamt"},
        {"How loud the game is as a whole. The volumes below count within it. With no segment lit the game is silent.",
         "Wie laut das ganze Spiel ist. Die Regler darunter gelten innerhalb davon. Leuchtet kein Feld, ist das Spiel stumm."},
        &ComfortSettings::master_volume));
    rows.push_back(volume_row("music_volume", {"Music", "Musik"},
        {"How loud the music is. With no segment lit it is off.",
         "Lautstärke der Musik. Leuchtet kein Feld, ist sie aus."}, &ComfortSettings::music_volume));
    rows.back().reset = [](ComfortSettings& v) { v.music_volume = kVolumeAuto; };
    rows.push_back(volume_row("effects_volume", {"Effects", "Effekte"},
        {"How loud weapons, explosions, engines and other effects are.",
         "Lautstärke von Waffen, Explosionen, Triebwerken und anderen Effekten."}, &ComfortSettings::effects_volume));
    rows.back().reset = [](ComfortSettings& v) { v.effects_volume = kVolumeAuto; };
    rows.push_back(beside_effects_row("clicks_volume", {"Clicks", "Klicks"},
        {"How loud a click on a button, a list or the map is. Until you set it, as loud as the effects.",
         "Lautstärke eines Klicks auf Knöpfe, Listen und Karte. Bis du sie einstellst, so laut wie die Effekte."},
        &ComfortSettings::clicks_volume));
    rows.push_back(beside_effects_row("films_volume", {"Films", "Filme"},
        {"How loud the films are. Until you set it, as loud as the effects.",
         "Lautstärke der Filme. Bis du sie einstellst, so laut wie die Effekte."}, &ComfortSettings::films_volume));
    rows.push_back(switch_row("background_mute", {"Silent in the background", "Stumm im Hintergrund"},
        {"While you work in another window or the game is minimised, nothing is heard. The game itself goes on.",
         "Solange du in einem anderen Fenster arbeitest oder das Spiel minimiert ist, ist nichts zu hören. Das Spiel selbst läuft weiter."},
        &ComfortSettings::background_mute));
    rows.push_back({"music_choice", SettingKind::choice, {"Pieces", "Stücke"},
        {"What plays on the map and the lists: the three pieces of the original, or every piece of the game in a mixed order. Battles, talks and other scenes keep their own music.",
         "Was auf Karte und Listen spielt: die drei Stücke des Originals oder alle Stücke des Spiels gemischt. Kämpfe, Gespräche und andere Szenen behalten ihre Musik."},
        [](const ComfortSettings& v) { return static_cast<int>(v.music_choice); },
        [](ComfortSettings& v, int choice) { v.music_choice = choice == 1 ? MusicChoice::all : MusicChoice::original; },
        kMusicChoices});
    rows.push_back(action_row("open:next_track", {"Next piece of music", "Nächstes Musikstück"},
        {"Another piece begins at once. Also the key {next_track}, on the map, the lists and in battles. Not while the music is off.",
         "Ein anderes Stück beginnt sofort. Auch Taste {next_track}, auf der Karte, in den Listen und im Kampf. Nicht, solange die Musik aus ist."}));
    rows.push_back(switch_row("music_crossfade", {"Soft change of the music", "Weicher Musikwechsel"},
        {"The new piece comes up while the old one goes down. Off = one after the other, as in the original.",
         "Das neue Stück wird lauter, während das alte leiser wird. Aus = eins nach dem anderen, wie im Original."},
        &ComfortSettings::music_crossfade));
    rows.push_back(switch_row("music_ducking", {"Music steps back for blasts", "Musik tritt zurück"},
        {"The music gets quieter for a moment when something blows up, a ship is boarded or a new turn is called.",
         "Die Musik wird kurz leiser, wenn etwas explodiert, ein Schiff geentert wird oder ein neuer Spielzug beginnt."},
        &ComfortSettings::music_ducking));
    rows.push_back(switch_row("music_rear", {"Music also from behind", "Musik auch von hinten"},
        {"With 5.1 or 7.1 speakers the music also comes softly from behind. In front it stays as it is. Films and clicks stay in front.",
         "Mit 5.1- oder 7.1-Lautsprechern kommt die Musik auch leise von hinten. Vorne bleibt sie, wie sie ist. Filme und Klicks bleiben vorne."},
        &ComfortSettings::music_rear));
    rows.push_back({"speakers", SettingKind::choice, {"Speakers", "Lautsprecher"},
        {"With headphones choose Headphones; if battles sound hollow, switch off the spatial sound of Windows. 5.1 and 7.1 only when the device has them. Needs \"Sound from its place\".",
         "Womit du hörst. Mit Kopfhörern wähle Kopfhörer; klingt ein Kampf hohl, schalte den Raumklang von Windows aus. 5.1 und 7.1 nur, wenn das Gerät sie hat. Braucht \"Klang vom Ort des Geschehens\"."},
        [](const ComfortSettings& v) { return static_cast<int>(v.speakers); },
        [](ComfortSettings& v, int kind) {
            v.speakers = static_cast<Speakers>(std::clamp(kind, 0, static_cast<int>(Speakers::surround_71)));
        },
        kSpeakerChoices});
    rows.back().reset = [](ComfortSettings& v) { v.speakers = Speakers::automatic; };
    rows.push_back(switch_row("sound_places", {"Sound from its place", "Klang vom Ort des Geschehens"},
        {"In battles and on the ground a sound comes from where it happens: left, right, and quieter outside the picture. Off = from the middle, as in the original.",
         "In Kämpfen und am Boden kommt ein Klang von dort, wo er entsteht: links, rechts und leiser außerhalb des Bildes. Aus = aus der Mitte wie im Original."},
        &ComfortSettings::sound_places));
    rows.push_back({"room_sound", SettingKind::choice, {"Echo of rooms", "Nachhall der Räume"},
        {"Effects sound as in a room: short on the bridge, long in the council hall and in talks (clicks too), faint on a planet. Music and films stay as they are.",
         "Effekte klingen wie in einem Raum: kurz auf der Brücke, lang im Saal des Rates und in Gesprächen (auch Klicks), schwach auf einem Planeten. Musik und Filme bleiben, wie sie sind."},
        [](const ComfortSettings& v) { return static_cast<int>(v.room_sound); },
        [](ComfortSettings& v, int kind) {
            v.room_sound = static_cast<RoomSound>(std::clamp(kind, 0, static_cast<int>(RoomSound::full)));
        },
        kRoomChoices});
    rows.push_back(switch_row("clean_sound", {"Less hiss", "Weniger Rauschen"},
        {"Music and effects sound smoother: the old 8 bit recordings are worked out anew. Off = as recorded.",
         "Musik und Effekte klingen glatter: Die alten 8-Bit-Aufnahmen werden neu berechnet. Aus = wie aufgenommen."},
        &ComfortSettings::clean_sound));

    rows.push_back({"widescreen", SettingKind::choice, {"Widescreen", "Breitbild"},
        {"Crisp = whole pixels only, so you see more. Fill = as large as possible, a little softer. Off (4:3), 16:9, 21:9 and 32:9 = always this shape: Resolution then offers only its sizes.",
         "Scharf = nur ganze Pixel, du siehst mehr. Füllend = so groß wie möglich, etwas weicher. Aus (4:3), 16:9, 21:9 und 32:9 = immer diese Form: Auflösung bietet dann nur solche Größen."},
        [](const ComfortSettings& v) { return static_cast<int>(v.widescreen); },
        [](ComfortSettings& v, int mode) {
            v.widescreen = static_cast<Widescreen>(std::clamp(mode, 0, kWidescreenCount - 1));
        },
        kWidescreenChoices});
    rows.back().window = true;  // a shape gives the window a size of that shape (app/display_rows.hpp, #2934)
    // The picture size (app/picture_row.hpp) is dimmed while this one is off, so "Defaults" sets both here.
    rows.back().reset = [](ComfortSettings& v) {
        v.widescreen = default_comfort_settings().widescreen;
        v.picture_size = 0;
    };
    rows.push_back(choice_row("fade_speed", {"Screen fades", "Überblendungen"},
        {"How fast one screen fades out and the next one fades in. Normal = as in the original.",
         "Wie schnell ein Bildschirm aus- und der nächste eingeblendet wird. Normal = wie im Original."},
        kFadeChoices, &ComfortSettings::fade_speed));
    rows.push_back(choice_row("animation_speed", {"Animations", "Animationen"},
        {"The pace of everything that moves or blinks on the screens. Normal = as in the original. Films keep their "
         "own pace.",
         "Das Tempo von allem, was sich bewegt oder blinkt. Normal = wie im Original. Filme behalten ihr eigenes "
         "Tempo."},
        kAnimationChoices, &ComfortSettings::animation_speed));
    rows.push_back(choice_row("pointer_scale", {"Size of the pointer", "Größe des Mauszeigers"},
        {"How large the mouse pointer is. 100% = its usual size. It still clicks at the same point.",
         "Wie groß der Mauszeiger ist. 100 % = seine übliche Größe. Er klickt weiter an derselben Stelle."},
        kPointerSizes, &ComfortSettings::pointer_size));
    rows.push_back({"pointer_moves", SettingKind::choice, {"Moving pointers", "Bewegte Mauszeiger"},
        {"The pointers of the races move a little. As other animations = still while those are off, with Calm pictures and with Epilepsy friendly. Always = also then.",
         "Die Mauszeiger der Völker bewegen sich ein wenig. Wie die Animationen = still, wenn diese aus sind, bei Ruhiger Anzeige und bei Epilepsiefreundlich. Immer = auch dann."},
        [](const ComfortSettings& v) { return static_cast<int>(v.pointer_moves); },
        [](ComfortSettings& v, int motion) {
            v.pointer_moves = static_cast<PointerMotion>(std::clamp(motion, 0, static_cast<int>(kPointerMotions.size()) - 1));
        },
        kPointerMotions});
    rows.push_back(switch_row("video_letterbox", {"Enlarge the films", "Filme vergrößern"},
        {"The intro and the endings are as large as the window allows. Off = the size of the original.",
         "Intro und Endfilme sind so groß, wie das Fenster es zulässt. Aus = Größe wie im Original."},
        &ComfortSettings::video_letterbox));
    rows.push_back(switch_row("skip_intro", {"Skip the intro", "Intro überspringen"},
        {"The game starts with the main menu, without the films before it.",
         "Das Spiel beginnt mit dem Hauptmenü, ohne die Filme davor."}, &ComfortSettings::skip_intro));

    add_monitor_rows(rows);
    add_access_rows(rows);
    add_original_rows(rows);

    rows.push_back(switch_row("overlay_scan_range", {"Scanner range", "Scanreichweite"},
        {"Galaxy map: a ring shows how far your colonies can detect ships.",
         "Sternenkarte: Ein Ring zeigt, wie weit deine Kolonien Schiffe entdecken."},
        kOverlays, &OverlaySettings::scan_range));
    rows.push_back(switch_row("overlay_colony_badges", {"Colonies per star", "Kolonien je Stern"},
        {"Galaxy map: the number of your colonies and outposts beside each of your stars.",
         "Sternenkarte: die Zahl deiner Kolonien und Außenposten neben jedem eigenen Stern."},
        kOverlays, &OverlaySettings::colony_badges));
    rows.push_back(switch_row("overlay_fleet_ships", {"Ships per fleet", "Schiffe je Flotte"},
        {"Galaxy map: the number of ships beside each of your fleets of two or more.",
         "Sternenkarte: die Zahl der Schiffe neben jeder eigenen Flotte ab zwei Schiffen."},
        kOverlays, &OverlaySettings::fleet_ships));
    rows.push_back(switch_row("overlay_arrivals", {"Arrival of fleets", "Ankunft der Flotten"},
        {"Galaxy map: the turns until your next fleet arrives, at the star it flies to.",
         "Sternenkarte: die Spielzüge bis zur Ankunft deiner nächsten Flotte, am Zielstern."},
        kOverlays, &OverlaySettings::arrivals));
    rows.push_back(switch_row("overlay_list_growth", {"Colonies: growth", "Kolonien: Wachstum"},
        {"Colonies list: population, its limit and its growth below the name of every colony.",
         "Kolonieliste: Bevölkerung, Grenze und Wachstum unter dem Namen jeder Kolonie."},
        kOverlays, &OverlaySettings::list_growth));
    for (const OverlayFlag& f : kMoreOverlayFlags) {
        rows.push_back(switch_row(f.key, {f.english, f.german}, {f.help_english, f.help_german}, kOverlays, f.member));
    }
    rows.push_back({"overlay_areas", SettingKind::choice, {kMapAreasEnglish, kMapAreasGerman},
        {kMapAreasHelpEnglish, kMapAreasHelpGerman},
        [](const ComfortSettings& v) { return static_cast<int>(v.overlays.areas); },
        [](ComfortSettings& v, int style) {
            v.overlays.areas = static_cast<MapAreaStyle>(std::clamp(style, 0, static_cast<int>(kMapAreaStyles.size()) - 1));
        },
        kAreaChoices});
    rows.push_back({"encyclopedia_hides", SettingKind::choice, {kBookHideEnglish, kBookHideGerman},
        {kBookHideHelpEnglish, kBookHideHelpGerman},
        [](const ComfortSettings& v) { return static_cast<int>(v.comforts.book_hide); },
        [](ComfortSettings& v, int hide) {
            v.comforts.book_hide = static_cast<BookHide>(std::clamp(hide, 0, static_cast<int>(kBookHides.size()) - 1));
        },
        kBookHideChoices});
    for (const ComfortFlag& f : kComfortFlags) {
        rows.push_back(switch_row(f.key, {f.english, f.german}, {f.help_english, f.help_german},
                                  &ComfortSettings::comforts, f.member));
    }

    rows.push_back({"log_keep", SettingKind::choice, {"Messages kept in the log", "Meldungen im Protokoll"},
        {"How many messages the message log keeps; the oldest are dropped.",
         "So viele Meldungen behält das Protokoll; die ältesten fallen weg."},
        [](const ComfortSettings& v) { return v.comforts.log_keep; },
        [](ComfortSettings& v, int keep) { v.comforts.log_keep = std::clamp(keep, kLogKeepMin, kLogKeepMax); },
        kLogKeepChoices});
    rows.push_back({"run_limit", SettingKind::choice, {"Turns in one run", "Spielzüge je Durchlauf"},
        {"When you run turns, at most this many follow one another.",
         "So viele Spielzüge laufen beim Durchlauf höchstens nacheinander ab."},
        [](const ComfortSettings& v) { return v.comforts.run_limit; },
        [](ComfortSettings& v, int turns) { v.comforts.run_limit = std::clamp(turns, kRunLimitMin, kRunLimitMax); },
        kRunLimitChoices});
    rows.push_back(action_row("open:battle_panel", {"Tiles of the battle panel...", "Felder der Kampfleiste..."},
        {"Which tiles a battle shows for your ship and the target, in which order, as a tile or as a tab.",
         "Welche Felder ein Kampf für dein Schiff und das Ziel zeigt, in welcher Reihenfolge, als Feld oder Reiter."}));
    rows.push_back(action_row("open:keys", {"Change the keys...", "Tasten ändern..."},
        {"Every action and its keys; click a key and press the new one.",
         "Jede Aktion mit ihren Tasten: eine Taste anklicken und die neue drücken."}));

    rows.push_back(switch_row("auto_save_every_turn", {"Save every turn", "Jeden Spielzug speichern"},
        {"Before every end of turn the game is saved in a slot of its own, beside the original's automatic save.",
         "Vor dem Ende jedes Spielzugs wird in einen eigenen Platz gespeichert, zusätzlich zum automatischen "
         "Spielstand des Originals."},
        &ComfortSettings::auto_save_every_turn));
    rows.push_back({"autosave_slots", SettingKind::choice, {"Auto-save files to keep", "Anzahl automatischer Spielstände"},
        {"How many saves \"Save every turn\" keeps; the oldest one is replaced.",
         "So viele Spielstände behält \"Jeden Spielzug speichern\"; der älteste wird ersetzt."},
        [](const ComfortSettings& v) { return v.comforts.autosave_slots; },
        [](ComfortSettings& v, int slots) {
            v.comforts.autosave_slots = std::clamp(slots, kAutosaveSlotsMin, kAutosaveSlotsMax);
        },
        kSlotChoices});
    rows.push_back(action_row("open:replay", {"Watch the game again...", "Spiel ansehen..."},
        {"Plays this game again from its first recorded turn, only to watch. Also the key {replay} on the map.",
         "Spielt dieses Spiel ab dem ersten aufgezeichneten Spielzug noch einmal, nur zum Zusehen. Auch Taste {replay}."}));
    rows.push_back(action_row("open:tips", {"Show tips again", "Tipps wieder zeigen"},
        {"Tips you have seen come once more.", "Tipps, die du schon gesehen hast, kommen noch einmal."}));
    rows.push_back({"language", SettingKind::choice, {"Language", "Sprache"},
        {"The language of the screens OpenMOO2 adds. The texts of the game come from your game data.",
         "Die Sprache der Fenster, die OpenMOO2 hinzufügt. Die Texte des Spiels kommen aus deinen Spieldaten."},
        [](const ComfortSettings& v) { return v.language == Language::german ? 1 : 0; },
        [](ComfortSettings& v, int german) { v.language = german != 0 ? Language::german : Language::english; },
        kLanguageChoices});
    rows.back().reset = stays;
    rows.push_back(action_row("open:own_sounds_list", {"Own sounds in use...", "Eigene Töne im Einsatz..."},
        {"Which of your files and mods replace which piece of music or sound, which files are not used and why, and where the folders are.",
         "Welche deiner Dateien und Mods welches Musikstück oder welchen Ton ersetzen, welche Dateien nicht verwendet werden und warum, und wo die Ordner sind."}));
    rows.push_back(action_row("open:own_pictures_list", {"Own pictures in use...", "Eigene Bilder im Einsatz..."},
        {"Which of your pictures and mouse pointers are in use, which are not and why, and where the folders are.",
         "Welche deiner Bilder und Mauszeiger im Einsatz sind, welche nicht und warum, und wo die Ordner sind."}));
    rows.push_back(action_row("open:import", {"Other copy of the game...", "Andere Kopie des Spiels..."},
        {"Imports another copy of your game. The running game is saved first, and the program restarts after the import. What you have changed on this page is kept then.",
         "Liest eine andere Kopie deines Spiels ein. Das laufende Spiel wird vorher gespeichert, nach dem Import startet das Programm neu. Was du auf dieser Seite geändert hast, bleibt dann erhalten."}));
    // clang-format on
    return rows;
}

}  // namespace

// A row for an on/off flag, a volume, or a choice among values.
SettingRow switch_row(std::string_view key, Bilingual label, Bilingual help, bool ComfortSettings::* flag) {
    return {key,
            SettingKind::on_off,
            label,
            help,
            [=](const ComfortSettings& v) { return v.*flag ? 1 : 0; },
            [=](ComfortSettings& v, int on) { v.*flag = on != 0; }};
}

SettingRow volume_row(std::string_view key, Bilingual label, Bilingual help, int ComfortSettings::* percent) {
    return {key, SettingKind::volume, label, help,
            // These pages are the Remake's.
            [=](const ComfortSettings& v) { return volume_in_use(v.*percent, false); },
            [=](ComfortSettings& v, int value) { v.*percent = std::clamp(value, kVolumeMin, kVolumeMax); }};
}

SettingRow choice_row(std::string_view key, Bilingual label, Bilingual help, std::span<const SettingChoice> choices,
                      int ComfortSettings::* value) {
    return {key,
            SettingKind::choice,
            label,
            help,
            [=](const ComfortSettings& v) { return v.*value; },
            [=](ComfortSettings& v, int wanted) { v.*value = wanted; },
            choices};
}

// A row that opens a window: it has no value of its own.
SettingRow action_row(std::string_view key, Bilingual label, Bilingual help) {
    return {
        key, SettingKind::action, label, help, [](const ComfortSettings&) { return 0; }, [](ComfortSettings&, int) {}};
}

std::string_view setting_action(const SettingRow& row) noexcept {
    return is_window_row(row.key) ? row.key.substr(kWindowRow.size()) : row.key;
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

std::string setting_choice_text(const ComfortSettings& values, const SettingRow& row, Language language) {
    const int now = row.get(values);
    const bool numbers = !row.choices.empty() && std::ranges::all_of(row.choices, [](const SettingChoice& c) {
        return c.label.en == std::to_string(c.value);
    });
    return numbers ? std::to_string(now) : std::string{setting_choice_label(values, row).in(language)};
}

}  // namespace openmoo2::ui
