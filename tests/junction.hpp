// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The second kind of folder link of Windows, a junction: unlike a symbolic link it needs no right of its own.
#if defined(_WIN32)
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#undef far  // words of our own code
#undef near

namespace openmoo2::test {

// Makes the folder `link`, which leads to the folder `target`; false when the system refuses it.
inline bool make_junction(const std::filesystem::path& link, const std::filesystem::path& target) {
    const std::wstring shown = std::filesystem::absolute(target).make_preferred().native();
    const std::wstring inside = L"\\??\\" + shown;  // the form the system itself uses
    std::vector<std::uint8_t> data;
    const auto put16 = [&data](std::size_t value) {
        data.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        data.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    };
    const auto put_text = [&put16](const std::wstring& text) {
        for (const wchar_t c : text) {
            put16(static_cast<std::size_t>(c));
        }
        put16(0);
    };
    const std::size_t inside_bytes = 2 * inside.size(), shown_bytes = 2 * shown.size();
    constexpr std::size_t kTag = 0xA0000003;  // a junction
    put16(kTag & 0xFFFFU);
    put16(kTag >> 16U);
    put16(8 + inside_bytes + 2 + shown_bytes + 2);  // bytes behind the next field
    put16(0);
    put16(0);  // the two names: where each begins, and its bytes without the end
    put16(inside_bytes);
    put16(inside_bytes + 2);
    put16(shown_bytes);
    put_text(inside);
    put_text(shown);
    std::error_code ec;
    std::filesystem::create_directory(link, ec);
    const HANDLE folder = ::CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (folder == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD used = 0;
    const bool made = ::DeviceIoControl(folder, FSCTL_SET_REPARSE_POINT, data.data(), static_cast<DWORD>(data.size()),
                                        nullptr, 0, &used, nullptr) != 0;
    ::CloseHandle(folder);
    return made;
}

}  // namespace openmoo2::test
#endif
