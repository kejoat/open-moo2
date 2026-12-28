// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A folder with a path of more than 300 letters in several alphabets (#2094). Each name stays within what Linux takes
// for one name (255 bytes); the whole path is far below its limit of 4096.
#pragma once

#include <filesystem>
#include <string>

namespace openmoo2::test {

inline std::filesystem::path long_folder(const std::filesystem::path& base) {
    // Umlauts, Cyrillic, Greek and Japanese: 40 letters each.
    const char8_t* const names[] = {
        u8"Spielstände für später, Ölfässer, Übung 1", u8"Сохранённые игры старого капитана флота 2",
        u8"Αποθηκευμένα παιχνίδια του ναυάρχου μας 3",
        u8"銀河の遠い果てにある古い艦隊の記録を大切に保管しておくためのフォルダー四番目です"};
    std::filesystem::path out = base;
    for (int round = 0; out.native().size() < base.native().size() + 300; ++round) {
        out /= std::u8string{names[round % 4]} + u8" " + static_cast<char8_t>(u8'a' + round);
    }
    return out;
}

}  // namespace openmoo2::test
