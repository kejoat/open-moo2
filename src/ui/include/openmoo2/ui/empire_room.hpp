// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the Remake's windows before a new game say about the number of empires (#647, docs/design/more-empires.md 4.6):
// why the number ends where it does and why it went down (S59). Own words in English and German, UTF-8.
#include <string>

#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// Title and text of the help box.
inline constexpr Bilingual kEmpireTitle{"Number of empires", "Anzahl der Reiche"};
inline constexpr Bilingual kEmpireHelp{
    "From 2 to 13 empires can play, you included, and every race plays only once. How many have room depends on the "
    "galaxy: a larger size or more stars hold more. The number of stars is chosen in the Rules window, button Galaxy. "
    "With more empires each one has less room, meets its neighbours sooner, and a turn takes longer. After the last "
    "number "
    "comes \"?\": a random number, which the game does not tell.",
    "Es spielen 2 bis 13 Reiche, deines mitgezählt, und jedes Volk nur einmal. Wie viele Platz haben, hängt von der "
    "Galaxie ab: In eine größere oder mit mehr Sternen passen mehr. Die Anzahl der Sterne steht im Fenster Regeln "
    "unter Galaxie. Je mehr Reiche, desto weniger Platz hat jedes, desto früher trifft es seine Nachbarn, und ein "
    "Spielzug dauert länger. Nach der letzten Zahl kommt \"?\": eine zufällige Anzahl, die das Spiel nicht verrät."};

// One sentence: the number is random, had to go down, or is the last one that fits; "" when none of these is so.
[[nodiscard]] std::string empire_note(const sim::EmpireRoom& room, Language language);
// For the pointer on the number: that sentence, or the number and the room, and what a click does.
[[nodiscard]] std::string empire_tooltip(const sim::EmpireRoom& room, Language language);
// The help box: that sentence, then kEmpireHelp.
[[nodiscard]] std::string empire_help(const sim::EmpireRoom& room, Language language);
// The number itself, "?" for a random one.
[[nodiscard]] std::string empire_number(const sim::EmpireRoom& room);
// The few words behind the number.
[[nodiscard]] std::string empire_room_words(const sim::EmpireRoom& room, Language language);

}  // namespace openmoo2::ui
