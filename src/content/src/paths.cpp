// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Paths: UTF-8 conversion, environment variables, the data folder and the program's folder.
#include "openmoo2/content/paths.hpp"

#include <cstdlib>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::content {

std::string to_utf8(const std::filesystem::path& path) {
    return path_to_text(path);
}

std::filesystem::path from_utf8(std::string_view text) {
    return path_from_text(text);
}

std::string to_upper_ascii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

std::string environment_variable(const char* name) {
#if defined(_WIN32)
    char* buffer = nullptr;
    std::size_t size = 0;
    std::string value;
    if (_dupenv_s(&buffer, &size, name) == 0 && buffer != nullptr) {
        value = buffer;
    }
    std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc)
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read at command start only
    return v != nullptr ? v : "";
#endif
}

std::filesystem::path xdg_folder(const char* variable) {
    std::filesystem::path folder(environment_variable(variable));
    return folder.is_absolute() ? folder : std::filesystem::path{};
}

bool runs_in_appimage(const std::filesystem::path& program_dir, const std::string& appdir) {
    std::error_code ec;
    return !program_dir.empty() && !appdir.empty() &&
           std::filesystem::equivalent(std::filesystem::path(appdir) / "usr" / "bin", program_dir, ec) && !ec;
}

std::filesystem::path default_data_dir() {
    if (const std::string over = environment_variable("OPENMOO2_DATA_DIR"); !over.empty()) {
        return std::filesystem::path(over);
    }
    if (const std::filesystem::path portable = portable_root(); !portable.empty()) {
        return portable / "data";
    }
#if defined(_WIN32)
    if (const std::string appdata = environment_variable("APPDATA"); !appdata.empty()) {
        return std::filesystem::path(appdata) / "OpenMOO2" / "data";
    }
    throw ImportError("io-error",
                      "cannot find the data folder: the environment variable APPDATA is not set "
                      "(use --data-dir or OPENMOO2_DATA_DIR)",
                      "no-appdata");
#else
    if (const std::filesystem::path xdg = xdg_folder("XDG_DATA_HOME"); !xdg.empty()) {
        return xdg / "OpenMOO2" / "data";
    }
    if (const std::string home = environment_variable("HOME"); !home.empty()) {
#if defined(__APPLE__)
        return std::filesystem::path(home) / "Library" / "Application Support" / "OpenMOO2" / "data";
#else
        return std::filesystem::path(home) / ".local" / "share" / "OpenMOO2" / "data";
#endif
    }
    throw ImportError("io-error",
                      "cannot find the data folder: neither XDG_DATA_HOME nor HOME is set "
                      "(use --data-dir or OPENMOO2_DATA_DIR)",
                      "no-home");
#endif
}

}  // namespace openmoo2::content

namespace openmoo2::content {

std::filesystem::path executable_dir() {
    std::error_code ec;
#if defined(_WIN32)
    std::wstring buffer(1024, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (n == 0 || n >= buffer.size()) {
        return {};
    }
    buffer.resize(n);
    return std::filesystem::path(buffer).parent_path();
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size + 1, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        return {};
    }
    return std::filesystem::weakly_canonical(std::filesystem::path(buffer.data()), ec).parent_path();
#else
    return std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

}  // namespace openmoo2::content
