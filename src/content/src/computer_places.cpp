// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The drives and places of this computer (computer_places.hpp).
#include "openmoo2/content/computer_places.hpp"

#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::content {
namespace fs = std::filesystem;

std::vector<ComputerPlace> computer_places() {
    std::vector<ComputerPlace> out;
    using Kind = ComputerPlace::Kind;
#if defined(_WIN32)
    if (const std::string own = environment_variable("USERPROFILE"); !own.empty()) {
        out.push_back({Kind::own_folder, from_utf8(own)});
    }
    const DWORD letters = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if ((letters & (1U << i)) == 0) {
            continue;
        }
        const wchar_t root[] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', 0};
        const UINT type = GetDriveTypeW(root);
        const Kind kind = type == DRIVE_REMOVABLE ? Kind::removable
                          : type == DRIVE_REMOTE  ? Kind::network
                          : type == DRIVE_CDROM   ? Kind::disc
                                                  : Kind::drive;
        out.push_back({kind, fs::path(root)});
    }
#else
    if (const std::string own = environment_variable("HOME"); !own.empty()) {
        out.push_back({Kind::own_folder, from_utf8(own)});
    }
    out.push_back({Kind::drive, fs::path("/")});
#if defined(__APPLE__)
    out.push_back({Kind::removable, fs::path("/Volumes")});
#else
    // The folders the media are mounted in, not the media: one that is gone must not hold up the picture.
    const std::string user = environment_variable("USER");
    out.push_back({Kind::removable, user.empty() ? fs::path("/run/media") : fs::path("/run/media") / user});
    out.push_back({Kind::removable, fs::path("/media")});
    out.push_back({Kind::drive, fs::path("/mnt")});
#endif
#endif
    OPENMOO2_LOG_DEBUG("content", "{} drives and places of this computer", out.size());
    return out;
}

NoDriveBoxes::NoDriveBoxes() noexcept {
#if defined(_WIN32)
    DWORD before = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &before);
    before_ = before;
#endif
}

NoDriveBoxes::~NoDriveBoxes() {
#if defined(_WIN32)
    SetThreadErrorMode(before_, nullptr);
#endif
}

}  // namespace openmoo2::content
