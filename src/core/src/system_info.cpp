// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The system the program runs on, for the start line of the log.
#include "openmoo2/core/system_info.hpp"

#include <format>
#include <string_view>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/utsname.h>

#include <fstream>
#endif

namespace openmoo2 {
namespace {

#if defined(_WIN32)
std::string system_name() {
    // The documented GetVersionEx() reports an old version to programs without a manifest entry for the new one.
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const FARPROC address = ntdll != nullptr ? GetProcAddress(ntdll, "RtlGetVersion") : nullptr;
    if (address == nullptr) {
        return "Windows";
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): how GetProcAddress works
    const auto get_version = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(address));
    if (get_version(&info) != 0) {
        return "Windows";
    }
    return std::format("Windows {}.{}.{}", info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber);
}
#else
std::string system_name() {
    utsname names{};
    if (uname(&names) != 0) {
        return "unknown system";
    }
    std::string out =
        std::format("{} {}", static_cast<const char*>(names.sysname), static_cast<const char*>(names.release));
    // The distribution stands in a file of `NAME="value"` lines.
    std::ifstream release("/etc/os-release");
    constexpr std::string_view kName = "PRETTY_NAME=";
    for (std::string line; std::getline(release, line);) {
        if (line.starts_with(kName)) {
            line.erase(0, kName.size());
            std::erase(line, '"');
            return std::format("{} ({})", line, out);
        }
    }
    return out;
}
#endif

constexpr std::string_view kProcessor =
#if defined(_M_X64) || defined(__x86_64__)
    "x64";
#elif defined(_M_ARM64) || defined(__aarch64__)
    "arm64";
#else
    "other processor";
#endif

}  // namespace

std::string system_info() {
    return std::format("{}, {}, {} cores", system_name(), kProcessor, std::thread::hardware_concurrency());
}

}  // namespace openmoo2
