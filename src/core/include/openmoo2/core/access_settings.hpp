// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Accessibility (#297, docs/design/accessibility.md): comfort settings of the Remake that change how things are shown,
// never a rule, a random draw or what a save holds. All off by default; Classic switches all off. The table is the one
// list of the switches: the settings file, the settings page and the first start are built from it.
#include <array>
#include <string_view>

namespace openmoo2 {

struct AccessSettings {
    bool signs = false;          // a shape beside everything that only the empire's colour tells apart
    bool line_colours = false;   // lines and marks in blue and orange instead of green and red
    bool large_boxes = false;    // small boxes and windows at double size where there is room
    bool messages_stay = false;  // the program's own messages stay until a key or a click
    bool calm = false;           // no blinking and pulsing highlights
    bool no_fades = false;       // no fades between screens, whatever the fade speed says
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

inline constexpr std::array<AccessFlag, 6> kAccessFlags{{
    {"access_signs", &AccessSettings::signs, "Signs beside the colours", "Zeichen zu den Farben",
     "A shape for every empire and a letter for every star class; dashed lines for what is not yours.",
     "Ein Zeichen für jedes Reich und ein Buchstabe für jede Sternklasse; fremde Linien gestrichelt."},
    {"access_line_colours", &AccessSettings::line_colours, "Blue and orange lines", "Blaue und orange Linien",
     "Lines and marks in blue and orange instead of green and red.",
     "Linien und Marken in Blau und Orange statt Grün und Rot."},
    {"access_large_boxes", &AccessSettings::large_boxes, "Larger boxes", "Größere Fenster",
     "Small boxes and help texts at double size where the picture has room for them.",
     "Kleine Fenster und Hilfetexte in doppelter Größe, wo im Bild Platz dafür ist."},
    {"access_messages_stay", &AccessSettings::messages_stay, "Messages wait for you", "Meldungen bleiben stehen",
     "A message such as \"Game saved\" stays until you press a key or click.",
     "Eine Meldung wie \"Spiel gespeichert\" bleibt, bis du eine Taste drückst oder klickst."},
    {"access_calm", &AccessSettings::calm, "Calm pictures", "Ruhige Anzeige",
     "Highlights and warnings no longer blink or pulse; they stay lit.",
     "Markierungen und Warnungen blinken und pulsieren nicht mehr, sie leuchten ruhig."},
    {"access_no_fades", &AccessSettings::no_fades, "No fades", "Keine Überblendungen",
     "Screens change at once, without fading out and in.", "Bildschirme wechseln sofort, ohne Aus- und Einblenden."},
}};

}  // namespace openmoo2
