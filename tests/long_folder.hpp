// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A folder with a path of more than 300 letters in several alphabets (#2094). Each name stays within what Linux takes
// for one name (255 bytes); the whole path is far below its limit of 4096.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#if defined(_WIN32)
// Declared here instead of through windows.h, whose macros (near, far) break other headers of the tests.
struct HKEY__;
extern "C" __declspec(dllimport) long __stdcall RegGetValueW(HKEY__*, const wchar_t*, const wchar_t*, unsigned long,
                                                             unsigned long*, void*, unsigned long*);
#endif

namespace openmoo2::test {

// What Windows itself says about its switch, read only. A test that skips asks: with the switch on, a program that
// cannot use long paths has lost its manifest.
inline bool windows_has_long_paths() noexcept {
#if defined(_WIN32)
    auto* const machine = reinterpret_cast<HKEY__*>(  // NOLINT: HKEY_LOCAL_MACHINE
        static_cast<std::intptr_t>(static_cast<std::int32_t>(0x80000002U)));
    constexpr unsigned long kOnlyNumber = 0x10;  // RRF_RT_REG_DWORD
    unsigned long value = 0;
    unsigned long size = sizeof(value);
    return ::RegGetValueW(machine, L"SYSTEM\\CurrentControlSet\\Control\\FileSystem", L"LongPathsEnabled", kOnlyNumber,
                          nullptr, &value, &size) == 0 &&
           value == 1;
#else
    return false;
#endif
}

// The same path as Windows takes it at any length, also with long paths switched off: for a test that has to make,
// move or remove what the program then cannot open.
inline std::filesystem::path past_the_limit(const std::filesystem::path& path) {
#if defined(_WIN32)
    std::filesystem::path whole = std::filesystem::absolute(path).lexically_normal();
    whole.make_preferred();
    return std::filesystem::path{L"\\\\?\\" + whole.native()};
#else
    return path;
#endif
}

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
