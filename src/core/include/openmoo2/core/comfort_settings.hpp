// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Comfort settings (#161, docs/design/settings.md): per-user preferences that never change a game result, are never
// stored in a save and are no rule options. The original's own game settings live here too (game_options.hpp), because
// the original keeps them outside the saves as well; one of them changes battles, in Classic: ship_initiative. This is
// the pure part (values and ranges); the text form is core/config_file.hpp, reading and writing app::settings_store.
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/access_settings.hpp"
#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/game_options.hpp"
#include "openmoo2/core/key_bindings.hpp"
#include "openmoo2/core/map_area_style.hpp"
#include "openmoo2/core/monitor_settings.hpp"

namespace openmoo2 {

// Quality-of-life overlays (#170, docs/design/overlays.md): information drawn on top of the original screens. They
// never change a rule or a result, so they are comfort settings, not rule options. Modern only; Classic forces all off.
struct OverlaySettings {
    bool scan_range = false;      // galaxy map: the scanner range of every own colony star
    bool colony_badges = false;   // galaxy map: a count of own colonies (+ outposts) at each own star
    bool fleet_ships = false;     // galaxy map: the ship count beside every own fleet icon
    bool arrivals = false;        // galaxy map: the turns until the first own fleet arrives, at the destination star
    bool list_growth = false;     // colonies list: population / maximum and growth under every colony name
    bool unexplored = false;      // galaxy map: a "?" at every star the viewer has not explored
    bool colony_state = false;    // galaxy map: a mark at own stars whose colonies shrink, are full or grow
    bool production = false;      // galaxy map: what the colonies of an own star build and for how long
    bool list_net = false;        // colonies list: net food, industry and research as numbers
    bool distances = false;       // planets list: the distance to the nearest own colony
    bool research_turns = false;  // research box: the turns until the project is done
    bool order_turns = false;     // galaxy map: the turns of own fleets that are ordered to move but have not left yet
    bool ship_range = false;      // galaxy map: how far the own ships can go
    MapAreaStyle areas = MapAreaStyle::off;  // galaxy map: the area each empire controls, in one of the styles (#698)
    bool fleet_figures = false;              // fleets screen: speed, range and command points of the shown fleet

    // True when a layer of the galaxy map (or the growth line of the list) is on.
    [[nodiscard]] constexpr bool any() const noexcept {
        return scan_range || colony_badges || fleet_ships || arrivals || list_growth || unexplored || colony_state ||
               production || order_turns || ship_range || areas != MapAreaStyle::off;
    }
    friend bool operator==(const OverlaySettings&, const OverlaySettings&) = default;
};

// One overlay switch: the key in the settings file and the texts of the settings page (as ComfortFlag).
struct OverlayFlag {
    std::string_view key;
    bool OverlaySettings::* member;
    std::string_view english;
    std::string_view german;
    std::string_view help_english;
    std::string_view help_german;
};

// The overlays added by #234 and #170; the first five have their own rows in ui/settings_rows.cpp.
inline constexpr std::array<OverlayFlag, 9> kMoreOverlayFlags{{
    {"overlay_unexplored", &OverlaySettings::unexplored, "Unexplored stars", "Unerforschte Sterne",
     "Galaxy map: a question mark at every star you have not explored.",
     "Sternenkarte: ein Fragezeichen an jedem unerforschten Stern."},
    {"overlay_colony_state", &OverlaySettings::colony_state, "Growth of the colonies", "Wachstum der Kolonien",
     "Galaxy map: shows at your stars whether a colony shrinks, is full or grows.",
     "Sternenkarte: zeigt an deinen Sternen, ob eine Kolonie schrumpft, voll ist oder wächst."},
    {"overlay_production", &OverlaySettings::production, "Turns still to build", "Restliche Bauzeit",
     "Galaxy map: the turns until the next colony of the star has finished what it builds. A red ! means: a colony "
     "builds nothing.",
     "Sternenkarte: die Spielzüge, bis die nächste Kolonie des Sterns ihren Auftrag fertig hat. Ein rotes ! heißt: "
     "Eine Kolonie baut nichts."},
    {"overlay_order_turns", &OverlaySettings::order_turns, "Travel time of new orders", "Reisezeit neuer Befehle",
     "Galaxy map: how many turns a fleet will need that has its order but has not left yet.",
     "Sternenkarte: wie viele Spielzüge eine Flotte brauchen wird, die ihren Befehl hat, aber noch nicht unterwegs "
     "ist."},
    {"overlay_ship_range", &OverlaySettings::ship_range, "Range of the ships", "Reichweite der Schiffe",
     "Galaxy map: how far your ships can go from your colonies and those of your allies.",
     "Sternenkarte: wie weit deine Schiffe von deinen Kolonien und denen deiner Verbündeten aus fliegen können."},
    {"overlay_fleet_figures", &OverlaySettings::fleet_figures, "Fleets: speed and range",
     "Flotten: Tempo und Reichweite",
     "Fleets screen: speed, range and command points of the shown fleet or of the selected ships.",
     "Flottenbildschirm: Tempo, Reichweite und Kommandopunkte der gezeigten Flotte oder der gewählten Schiffe."},
    {"overlay_research_turns", &OverlaySettings::research_turns, "Research: turns left", "Forschung: Restdauer",
     "Research box: about how many turns every project takes.",
     "Forschungsfenster: wie viele Spielzüge jedes Projekt ungefähr dauert."},
    {"overlay_list_net", &OverlaySettings::list_net, "Colonies: net output", "Kolonien: Nettoertrag",
     "Colonies list: how much food, industry and research every colony has left after its own use.",
     "Kolonieliste: wie viel Nahrung, Industrie und Forschung jeder Kolonie nach Abzug ihres Verbrauchs bleibt."},
    {"overlay_distances", &OverlaySettings::distances, "Planets: distance", "Planeten: Entfernung",
     "Planets list: how far your nearest colony is, in parsecs.",
     "Planetenliste: Entfernung zur nächsten eigenen Kolonie in Parsec."},
}};

// The language of the remake's own windows (Rules window, settings screen; #194). The game's texts come from the
// player's data and follow its language; this only picks the remake's own texts.
enum class Language : unsigned char { english, german };

// Widescreen (#164, #438, docs/design/widescreen.md, tall-screens.md), Modern only: off = the 640x480 screen with bars;
// crisp = screens as wide and high as the window at a whole-number scale, where that adds few enough rows; fill =
// always 480 rows as high as the window. The default is for new players; a file without the line means crisp, the
// default until 2026-12-25 (silent_file_config, #1055). The shapes (#2934): as fill, in a picture of that shape.
enum class Widescreen : unsigned char { off, crisp, fill, shape_16_9, shape_21_9, shape_32_9 };
inline constexpr int kWidescreenCount = 6;
// Whether the picture is enlarged as Widescreen::fill does.
[[nodiscard]] constexpr bool fills_window(Widescreen setting) noexcept {
    return setting >= Widescreen::fill;
}
// Whether the picture always has one shape; off is the original's 4:3.
[[nodiscard]] constexpr bool keeps_shape(Widescreen setting) noexcept {
    return setting != Widescreen::crisp && setting != Widescreen::fill;
}

// The player's own selections of rules and bug fixes in the Rules window of the Remake, in the words of
// sim/remembered_rules.hpp; unset = there is none.
inline constexpr std::size_t kOwnRulePlaces = 3;
struct OwnRuleSets {
    std::optional<std::vector<std::string>> custom{};  // the last own choice, whatever preset is picked now (#1686)
    std::array<std::optional<std::vector<std::string>>, kOwnRulePlaces> places{};  // kept by the player (#1687)
    friend bool operator==(const OwnRuleSets&, const OwnRuleSets&) = default;
};

// Which music the everyday screens have (#1882), Remake only: the original's three pieces, or every piece of the game
// in a mixed order. Battles, talks and the other scenes keep theirs.
enum class MusicChoice : unsigned char { original, all };
// Whether the peoples' pointers move (#2440, #2936): as the other animations do, or whatever those say.
enum class PointerMotion : unsigned char { as_others, always, never };
// `animations`: the game's own switch is on; `calm`: calm pictures or epilepsy friendly.
[[nodiscard]] constexpr bool pointers_move(PointerMotion motion, bool animations, bool calm) noexcept {
    return motion == PointerMotion::always || (motion == PointerMotion::as_others && animations && !calm);
}

// What the player listens with (#1875), Remake only: with headphones the sounds that have a place lie around the head
// (#1878), with 5.1 and 7.1 around the room (#1879). Automatic = as many speakers as the device has; more than that are
// never used.
enum class Speakers : unsigned char { automatic, stereo, headphones, surround_51, surround_71 };

// The echo of the rooms (#1880), Remake only: bridge, council hall, planet.
enum class RoomSound : unsigned char { off, subtle, full };

struct ComfortSettings {
    Language language = Language::english;
    // False = `auto`: nobody chose a language yet, the own windows follow the language of the game data.
    bool language_chosen = false;
    // The language of the original's texts, where the game data have several (#1565); also in Classic.
    DataLanguage data_language = DataLanguage::automatic;
    // Volumes in percent, 0 (silent) .. 100 (as recorded). kVolumeAuto = nobody has set one: volume_in_use() says what
    // counts then (#1677). The settings in use (effective_comfort_settings) always hold a number of percent.
    int music_volume = -1;
    int effects_volume = -1;
    // Remake only (#1873): one volume over all others, and those of clicks and films. Auto = as loud as the effects,
    // which held all three until then.
    int master_volume = 100;
    int clicks_volume = -1;
    int films_volume = -1;
    bool background_mute = false;  // Remake: silent while another window has the keys or this one is minimised (#1874)
    // Remake, both off at first (#1877): the tracks overlap when the music changes; the music steps back for blasts.
    bool music_crossfade = false;
    MusicChoice music_choice = MusicChoice::original;
    std::string sound_device{};  // the name of the sound device (UTF-8, #1875); empty = the system's default
    Speakers speakers = Speakers::automatic;
    bool sound_places = true;  // Remake: a sound of a battle comes from where it happens (#1979)
    RoomSound room_sound = RoomSound::off;
    bool clean_sound = false;  // Remake: the 8 bit sounds smoother and with less hiss (#1881)
    bool music_ducking = false;
    bool music_rear = false;  // Remake: with 5.1 and 7.1 the music also comes softly from behind (#1879)
    int voice_volume = 100;
    // Speed in percent of the original's: 100 = as the original. Fades: 0 = no fades at all, 25 .. 400 otherwise.
    int fade_speed = 100;
    // Animations and the screen clock (blinking, scrolling, ...), 25 .. 400; videos always play at their own speed.
    int animation_speed = 100;
    int pointer_size = 100;  // Remake: the mouse pointer in percent of its usual size (#2425, #2981)
    PointerMotion pointer_moves = PointerMotion::as_others;  // Remake: the peoples' pointers move a little (#2440)
    bool skip_intro = false;                                 // no start-up videos
    bool auto_save_every_turn = false;  // an own auto-save slot before every turn end, on top of the original's cadence
    bool video_letterbox = true;        // Remake: films as large as the window allows (#520)
    OverlaySettings overlays{};         // Modern: information layers on the original screens (off = original look)
    ComfortFeatures comforts{};         // Modern: keys, quick save, warnings, wheel, tooltips (#234)
    // Whether the player knows of the choice of the game's texts (#1588). A file from before says no.
    bool data_language_told = true;
    bool tutorial_offered = false;   // the question of the first start was answered (#306)
    bool network_hint_read = false;  // what a person reads before the first game over a network (S53, #2595)
    bool tip_wait_all_told = false;  // the tip about the key for all ships of a battle has come (#1053)
    AccessSettings access{};
    KeyBindings keys{};  // the player's own keys (#299)            // Modern: accessibility (#297), all off by default
    Widescreen widescreen = Widescreen::fill;
    // Modern, not with Widescreen::off (#454, #1117): window pixels per dot of the picture, 1 .. kPictureSizeMax; 0 =
    // automatic. Where it does not fit the window, render::compute_presentation takes the nearest one that does.
    int picture_size = 0;
    // The rules of the player's last new game, per mode, offered again in the next Rules window (open-decisions A1):
    // the word of a preset, or ids, with a minus before those left out (sim/remembered_rules.hpp, #1027); an empty list
    // = "None". Unset = never chosen: the mode's default preset. This only pre-selects; the rules of a game are still
    // chosen in the window and stored in its sidecar.
    std::optional<std::vector<std::string>> last_rules_classic{};
    std::optional<std::vector<std::string>> last_rules_remake{};
    OwnRuleSets own_rules{};  // Remake only
    // How many of the kMovedSettings `last_rules_remake` speaks for; the others are still taken from `game` when a new
    // Remake game is offered its rules (#940).
    int moved_settings = 0;
    // The mods of the window Mods in their order (#158, app/mod_choice.hpp): "example.busy-yards:1a2b3c4d", with a
    // minus in front when it is switched off. They only choose what the next new game begins with.
    std::vector<std::string> mods{};
    // Where the player has set a switch of the rules otherwise than a mod wants it (#2942, sim/mod_switches.hpp):
    // "example.no-holes:-opt.galaxy.no_wormholes". Remake only.
    std::vector<std::string> rules_against_mods{};
    // The player's build lists (#295), in his order. The switch is ComfortFeatures::build_lists.
    std::vector<BuildList> build_lists{};
    // The folder of the save games (#236, docs/design/save-games.md), UTF-8; empty = the per-user default folder.
    std::string save_dir{};
    // The switches of the original's own settings dialog; both modes.
    GameOptions game{};

    MonitorSettings monitor{};  // the look of an old monitor (#307), both modes
    friend bool operator==(const ComfortSettings&, const ComfortSettings&) = default;
};

inline constexpr int kVolumeMin = 0;
inline constexpr int kVolumeMax = 100;
inline constexpr int kVolumeAuto = -1;
// The volume that counts for a stored one: as long as the player has set none, the original begins at half
// (docs/re/game-audio.md) and so does Classic; the Remake plays as recorded.
[[nodiscard]] constexpr int volume_in_use(int stored, bool classic) noexcept {
    return stored != kVolumeAuto ? stored : classic ? 50 : kVolumeMax;
}
// The volume of the clicks or of the films: that of the effects as long as the player has set none.
[[nodiscard]] constexpr int volume_beside_effects(int stored, int effects_in_use) noexcept {
    return stored != kVolumeAuto ? stored : effects_in_use;
}
inline constexpr int kFadeSpeedMax = 400;
inline constexpr int kAnimationSpeedMin = 25;
inline constexpr int kAnimationSpeedMax = 400;
inline constexpr int kPointerSizeMin = 50;
inline constexpr int kPointerSizeMax = 200;  // a larger number of an older file counts as this (#2615)
inline constexpr int kPictureSizeMax = 16;   // 15360x8640 has room for 18; its automatic size is the largest anyway

// The values of a fresh install: the original's look and behaviour, plus the comforts that wait for a key or the wheel.
[[nodiscard]] inline ComfortSettings default_comfort_settings() noexcept {
    return {};
}

// The settings Classic really uses (ADR 0004, ADR 0006): everything that changes how the game looks or plays stays as
// in the original (fade, animation speed, video scaling, the extra auto-save); only the device-level comforts
// (volumes, skipping the start-up videos) and the original's own game settings are taken from the user's
// file.
[[nodiscard]] ComfortSettings effective_comfort_settings(const ComfortSettings& stored, bool classic) noexcept;

struct ComfortParse {
    ComfortSettings settings{};
    std::vector<std::string> warnings{};  // one sentence per problem line: names the line, the key and the value
};

// The comfort part of a configuration text (config_file.hpp has the format and the table of keys).
[[nodiscard]] ComfortParse parse_comfort_settings(std::string_view text);

// A whole configuration file with these comfort settings and the defaults for the rest.
[[nodiscard]] std::string format_comfort_settings(const ComfortSettings& settings);

}  // namespace openmoo2
