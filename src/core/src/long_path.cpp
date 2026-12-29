// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whether long paths can be used here (long_path.hpp).
#include "openmoo2/core/long_path.hpp"

#include <atomic>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace openmoo2 {
namespace {

std::atomic<int> assumed_off{0};

}  // namespace

bool long_paths_usable() noexcept {
    if (assumed_off.load() != 0) {
        return false;
    }
#if defined(_WIN32)
    // Windows' own answer for this process: its manifest and the switch of the system together.
    static const bool usable = [] {
        const HMODULE system = ::GetModuleHandleW(L"ntdll.dll");
        if (system == nullptr) {
            return false;
        }
        using Ask = BOOLEAN(NTAPI*)();
        const auto ask = reinterpret_cast<Ask>(  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            reinterpret_cast<void*>(             // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                ::GetProcAddress(system, "RtlAreLongPathsEnabled")));
        return ask != nullptr && ask() != FALSE;
    }();
    return usable;
#else
    return true;
#endif
}

bool path_too_long(const std::filesystem::path& path, std::size_t limit, const std::error_code& error) noexcept {
    if (error == std::errc::filename_too_long) {
        return true;
    }
    if (long_paths_usable()) {
        return false;
    }
#if defined(_WIN32)
    if (path.native().starts_with(L"\\\\?\\")) {  // written so, Windows takes any length without the switch
        return false;
    }
#endif
    // Windows counts the whole path, also of one that is written short.
    std::error_code ec;
    const std::filesystem::path whole = std::filesystem::absolute(path, ec).lexically_normal();
    return (ec ? path : whole).native().size() >= limit;
}

LongPathsAssumedOff::LongPathsAssumedOff() noexcept {
    ++assumed_off;
}
LongPathsAssumedOff::~LongPathsAssumedOff() {
    --assumed_off;
}

}  // namespace openmoo2
