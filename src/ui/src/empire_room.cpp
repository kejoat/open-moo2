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
        return de ? std::format(
                        "Hier haben {} Reiche Platz. Mit mehr Sternen oder in einer größeren Galaxie sind es mehr.",
                        room.most)
                  : std::format("{} empires have room here. More stars or a larger galaxy hold more.", room.most);
    }
    return {};
}

// What there is to say about the number, and how to change it.
std::string empire_tooltip(const sim::EmpireRoom& room, Language language) {
    const bool de = language == Language::german;
    if (room.random) {
        return de ? std::format(
                        "Eine zufällige Anzahl: 2 bis {} Reiche, deines mitgezählt. Sie bleibt geheim.\n"
                        "Klick oder Mausrad nach oben: wieder eine feste Zahl.",
                        room.most)
                  : std::format(
                        "A random number: 2 to {} empires, you included. It stays secret.\n"
                        "Click or mouse wheel up: a fixed number again.",
                        room.most);
    }
    std::string out;
    if (const std::string note = empire_note(room, language); !note.empty()) {
        out = note + (de ? " Deines ist mitgezählt." : " You are included.");
    } else {
        out = de ? std::format("{} Reiche, deines mitgezählt. In dieser Galaxie haben {} Platz.", room.players(),
                               room.most)
                 : std::format("{} empires, you included. This galaxy has room for {}.", room.players(), room.most);
    }
    if (room.players() == room.most) {
        return out + (de ? "\nKlick: eine zufällige Anzahl. Mausrad: weniger."
                         : "\nClick: a random number. Mouse wheel: fewer.");
    }
    return out +
           (de ? "\nKlick: eines mehr. Mausrad: mehr oder weniger." : "\nClick: one more. Mouse wheel: more or fewer.");
}

std::string empire_help(const sim::EmpireRoom& room, Language language) {
    const std::string note = empire_note(room, language);
    return (note.empty() ? note : note + " ") + std::string{kEmpireHelp.in(language)};
}

std::string empire_number(const sim::EmpireRoom& room) {
    return room.random ? std::string{"?"} : std::format("{}", room.players());
}

std::string empire_room_words(const sim::EmpireRoom& room, Language language) {
    return std::format("{} {}", language == Language::german ? "Platz für" : "room for", room.most);
}

}  // namespace openmoo2::ui
