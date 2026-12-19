// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/settings_store.hpp"

#include <format>
#include <fstream>
#include <iterator>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/paths.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;

fs::path default_settings_file() {
    if (const std::string over = content::environment_variable("OPENMOO2_CONFIG_DIR"); !over.empty()) {
        return content::from_utf8(over) / "settings.ini";
    }
    if (const fs::path portable = content::portable_root(); !portable.empty()) {
        return portable / "settings.ini";
    }
#if defined(_WIN32)
    if (const std::string appdata = content::environment_variable("APPDATA"); !appdata.empty()) {
        return fs::path(appdata) / "OpenMOO2" / "settings.ini";
    }
#else
    if (const std::string xdg = content::environment_variable("XDG_CONFIG_HOME"); !xdg.empty()) {
        return fs::path(xdg) / "OpenMOO2" / "settings.ini";
    }
    if (const std::string home = content::environment_variable("HOME"); !home.empty()) {
#if defined(__APPLE__)
        return fs::path(home) / "Library" / "Application Support" / "OpenMOO2" / "settings.ini";
#else
        return fs::path(home) / ".config" / "OpenMOO2" / "settings.ini";
#endif
    }
#endif
    return {};
}

fs::path default_saves_dir() {
    try {
        return content::default_data_dir().parent_path() / "saves";
    } catch (const content::ImportError&) {
        return {};
    }
}

LoadedSettings load_settings(const fs::path& file) {
    LoadedSettings out;
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        return out;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        out.warnings.push_back(std::format("cannot read '{}'; the default settings are used", content::to_utf8(file)));
        return out;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    ComfortParse parsed = parse_comfort_settings(text);
    out.found = true;
    out.settings = parsed.settings;
    for (std::string& w : parsed.warnings) {
        out.warnings.push_back(std::format("'{}' {}", content::to_utf8(file), w));
    }
    return out;
}

std::string save_settings(const fs::path& file, const ComfortSettings& settings) {
    std::error_code ec;
    if (file.has_parent_path()) {
        fs::create_directories(file.parent_path(), ec);
        if (ec) {
            return std::format("cannot create the folder of '{}': {}", content::to_utf8(file), ec.message());
        }
    }
    fs::path tmp = file;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << format_comfort_settings(settings);
        out.flush();
        if (!out) {
            return std::format("cannot write '{}'", content::to_utf8(tmp));
        }
    }
    fs::rename(tmp, file, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return std::format("cannot replace '{}'", content::to_utf8(file));
    }
    return {};
}

}  // namespace openmoo2::app
