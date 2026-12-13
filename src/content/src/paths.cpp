#include "openmoo2/content/paths.hpp"

#include <cstdlib>

#include "openmoo2/content/error.hpp"

namespace openmoo2::content {

std::string to_utf8(const std::filesystem::path& path) {
    const std::u8string u = path.u8string();
    return {reinterpret_cast<const char*>(u.data()), u.size()};
}

std::filesystem::path from_utf8(std::string_view text) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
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

std::filesystem::path default_data_dir() {
    if (const std::string over = environment_variable("OPENMOO2_DATA_DIR"); !over.empty()) {
        return std::filesystem::path(over);
    }
#if defined(_WIN32)
    if (const std::string appdata = environment_variable("APPDATA"); !appdata.empty()) {
        return std::filesystem::path(appdata) / "OpenMOO2" / "data";
    }
    throw ImportError("io-error",
                      "cannot find the data folder: the environment variable APPDATA is not set "
                      "(use --data-dir or OPENMOO2_DATA_DIR)");
#else
    if (const std::string xdg = environment_variable("XDG_DATA_HOME"); !xdg.empty()) {
        return std::filesystem::path(xdg) / "OpenMOO2" / "data";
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
                      "(use --data-dir or OPENMOO2_DATA_DIR)");
#endif
}

}  // namespace openmoo2::content
