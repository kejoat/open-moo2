// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Accessibility (#297, docs/design/accessibility.md): comfort settings of the Remake that change how things are shown,
// never a rule, a random draw or what a save holds. All off by default; Classic switches all off. The table is the one
// list of the switches: the settings file, the settings page and the first start are built from it.
#include <array>
#include <cstddef>
#include <string_view>

namespace openmoo2 {

// The one choice for colour sight (#463): it sets the two switches about colours below. `own`: a player changed them.
enum class ColourSight : unsigned char { normal, red_green, blue_yellow, none, own };

struct AccessSettings {
    ColourSight sight = ColourSight::normal;
    bool signs = false;          // a shape beside everything that only the empire's colour tells apart
    bool line_colours = false;   // lines and marks in blue and orange instead of green and red
    bool large_boxes = false;    // small boxes and windows at double size where there is room
    bool messages_stay = false;  // messages, also a boarding's result, stay until a key or a click
    bool calm = false;           // no blinking and pulsing highlights; flashes in battles weaker
    bool no_fades = false;       // no fades between screens, whatever the fade speed says
    bool epilepsy = false;       // nothing flashes more than three times a second; `calm` comes with it (#2498)
    friend bool operator==(const AccessSettings&, const AccessSettings&) = default;
};

// One switch: the key in the settings file, the value it stands for and its texts (UTF-8), as ComfortFlag.
struct AccessFlag {
    std::string_view key;
    bool AccessSettings::* member;
    std::string_view english;
    std::string_view german;
    std::string_view help_english;
    std::string_view help_german;
};

inline constexpr std::array<AccessFlag, 7> kAccessFlags{{
    {"access_signs", &AccessSettings::signs, "Signs beside the colours", "Zeichen zu den Farben",
     "A shape for every empire and a letter for every star class; dashed lines for what is not yours.",
     "Ein Zeichen für jedes Reich und ein Buchstabe für jede Sternklasse; fremde Linien gestrichelt."},
    {"access_line_colours", &AccessSettings::line_colours, "Blue and orange lines", "Blaue und orange Linien",
     "Lines and marks in blue and orange instead of green and red.",
     "Linien und Marken in Blau und Orange statt Grün und Rot."},
    {"access_large_boxes", &AccessSettings::large_boxes, "Larger boxes", "Größere Fenster",
     "Questions, help boxes, messages and tooltips two or three times as large where the picture has room.",
     "Fragen, Hilfefenster, Meldungen und Kurzhilfen zwei- bis dreimal so groß, wo im Bild Platz dafür ist."},
    {"access_messages_stay", &AccessSettings::messages_stay, "Messages wait for you", "Meldungen bleiben stehen",
     "Messages stay until you press a key or click. A battle on AUTO waits for it, too, after a boarding.",
     "Meldungen bleiben, bis du klickst oder eine Taste drückst. Auch ein Kampf mit AUTO wartet nach dem Entern "
     "darauf."},
    {"access_calm", &AccessSettings::calm, "Calm pictures", "Ruhige Anzeige",
     "Highlights and warnings stay lit instead of blinking. Flashes in battles are weaker. Films and moving scenes go "
     "on.",
     "Markierungen und Warnungen leuchten ruhig, statt zu blinken. Blitze in Kämpfen sind schwächer. Filme und bewegte "
     "Szenen laufen weiter."},
    {"access_no_fades", &AccessSettings::no_fades, "No fades", "Keine Überblendungen",
     "Screens change at once, without fading out and in.", "Bildschirme wechseln sofort, ohne Aus- und Einblenden."},
    {"access_epilepsy", &AccessSettings::epilepsy, "Epilepsy friendly", "Epilepsiefreundlich",
     "Less flashing: shields and burning webs in battles change slowly and are a little darker. Includes \"Calm "
     "pictures\". No promise of medical safety.",
     "Weniger Blitzen: Schilde und Netze im Kampf ändern sich langsam und sind etwas dunkler. Enthält \"Ruhige "
     "Anzeige\". Keine Zusage medizinischer Sicherheit."},
}};

// One choice for colour sight: its word in the settings file, the switches it sets and its texts (UTF-8).
struct ColourSightChoice {
    ColourSight sight;
    std::string_view word;
    bool signs;
    bool line_colours;
    std::string_view english;
    std::string_view german;
};

// In the order of the enumeration. Blue and orange lines only help red-green blindness: for blue-yellow blindness green
// and red stay far apart, and without any colours blue and orange are equally bright (docs/design/accessibility.md).
inline constexpr std::array<ColourSightChoice, 5> kColourSights{{
    {ColourSight::normal, "normal", false, false, "No help", "Keine Hilfe"},
    {ColourSight::red_green, "red_green", true, true, "Red-green", "Rot-Grün"},
    {ColourSight::blue_yellow, "blue_yellow", true, false, "Blue-yellow", "Blau-Gelb"},
    {ColourSight::none, "none", true, false, "No colours", "Keine Farben"},
    {ColourSight::own, "own", false, false, "Custom", "Eigene Wahl"},
}};
inline constexpr std::string_view kColourSightEnglish = "Colour blindness";
inline constexpr std::string_view kColourSightGerman = "Farbenblindheit";
inline constexpr std::string_view kColourSightHelpEnglish =
    "Which colours you cannot tell apart. The choice switches on what helps below.";
inline constexpr std::string_view kColourSightHelpGerman =
    "Welche Farben du nicht unterscheiden kannst. Die Auswahl schaltet die passenden Hilfen darunter ein.";

[[nodiscard]] constexpr const ColourSightChoice& colour_sight_choice(ColourSight sight) noexcept {
    return kColourSights[static_cast<std::size_t>(sight)];
}

// Takes a choice and sets its two switches; `own` leaves them as they are.
constexpr void choose_colour_sight(AccessSettings& s, ColourSight sight) noexcept {
    s.sight = sight;
    if (sight != ColourSight::own) {
        s.signs = colour_sight_choice(sight).signs;
        s.line_colours = colour_sight_choice(sight).line_colours;
    }
}

// After a change of the single switches: the choice stays while they fit it, else it is the first one that fits, else
// the player's own.
constexpr void fit_colour_sight(AccessSettings& s) noexcept {
    const auto fits = [&s](const ColourSightChoice& c) {
        return c.sight != ColourSight::own && c.signs == s.signs && c.line_colours == s.line_colours;
    };
    if (fits(colour_sight_choice(s.sight))) {
        return;
    }
    s.sight = ColourSight::own;
    // Signs alone fit two choices, so they stay the player's own.
    for (const ColourSight only : {ColourSight::normal, ColourSight::red_green}) {
        if (fits(colour_sight_choice(only))) {
            s.sight = only;
        }
    }
}

// What a settings file means: a kind of colour blindness sets its switches, whatever their own lines say; `normal` and
// `own` leave them to their lines (files from before the choice have only those).
constexpr void apply_colour_sight(AccessSettings& s) noexcept {
    if (s.sight != ColourSight::normal && s.sight != ColourSight::own) {
        choose_colour_sight(s, s.sight);
    } else {
        fit_colour_sight(s);
    }
}

}  // namespace openmoo2
