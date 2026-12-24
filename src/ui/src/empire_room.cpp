// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/empire_room.hpp"

#include <format>

namespace openmoo2::ui {

// Why there are not more empires.
std::string empire_note(const sim::EmpireRoom& room, Language language) {
    const bool de = language == Language::german;
    if (room.random) {
        return de ? std::format("2 bis {} Reiche. Die Anzahl bleibt geheim.", room.most)
                  : std::format("From 2 to {} empires. The number stays secret.", room.most);
    }
    if (room.lowered()) {
        return de ? std::format("Hier haben nur {} Reiche Platz, darum sind es jetzt {} statt {}.", room.most,
                                room.most, room.wanted)
                  : std::format("Only {} empires have room here, so there are now {} instead of {}.", room.most,
                                room.most, room.wanted);
    }
    if (room.full()) {
        return de ? std::format("Hier haben {} Reiche Platz, bei mehr Sternen oder Größe mehr.", room.most)
                  : std::format("{} empires have room here. More stars or a larger galaxy hold more.", room.most);
    }
    return {};
}

// The number, the most, and how to change it.
std::string empire_tooltip(const sim::EmpireRoom& room, Language language) {
    if (room.random) {
        return language == Language::german
                   ? std::format(
                         "Eine zufällige Anzahl: 2 bis {} Reiche, deines mitgezählt.\nKlick oder Mausrad nach oben: "
                         "wieder eine feste Zahl.",
                         room.most)
                   : std::format(
                         "A random number: 2 to {} empires, you included.\nClick or mouse wheel up: a fixed number "
                         "again.",
                         room.most);
    }
    return language == Language::german
               ? std::format(
                     "{} Reiche, deines mitgezählt. In dieser Galaxie haben {} Platz.\nKlick: eines mehr. "
                     "Mausrad: mehr oder weniger.",
                     room.players(), room.most)
               : std::format(
                     "{} empires, you included. This galaxy has room for {}.\nClick: one more. Mouse wheel: "
                     "more or fewer.",
                     room.players(), room.most);
}

std::string empire_number(const sim::EmpireRoom& room) {
    return room.random ? std::string{"?"} : std::format("{}", room.players());
}

std::string empire_room_words(const sim::EmpireRoom& room, Language language) {
    return std::format("{} {}", language == Language::german ? "Platz für" : "room for", room.most);
}

}  // namespace openmoo2::ui
