// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/empire_room.hpp"

#include <format>

namespace openmoo2::ui {

// Why there are not more empires.
std::string empire_note(const sim::EmpireRoom& room, Language language) {
    const bool de = language == Language::german;
    if (room.lowered()) {
        return de ? std::format("In dieser Galaxie haben nur {} Reiche Platz, darum sind es jetzt {} statt {}.",
                                room.most, room.most, room.wanted)
                  : std::format("This galaxy has room for only {} empires, so there are now {} instead of {}.",
                                room.most, room.most, room.wanted);
    }
    if (room.full()) {
        return de ? std::format(
                        "In dieser Galaxie haben {} Reiche Platz. In eine größere oder mit mehr Sternen "
                        "passen mehr.",
                        room.most)
                  : std::format("This galaxy has room for {} empires. A larger one or more stars hold more.",
                                room.most);
    }
    return {};
}

// The number, the most, and how to change it.
std::string empire_tooltip(const sim::EmpireRoom& room, Language language) {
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

std::string empire_room_words(const sim::EmpireRoom& room, Language language) {
    return std::format("{} {}", language == Language::german ? "Platz für" : "room for", room.most);
}

}  // namespace openmoo2::ui
