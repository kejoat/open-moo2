#include "openmoo2/content/source.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <fstream>
#include <sstream>
#include <utility>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace openmoo2::content {
namespace fs = std::filesystem;
namespace {

// ---- Valve text format (VDF/ACF): "key" "value" and "key" { ... } -------------------------------------------------

struct VdfNode {
    std::string key{};
    std::string value{};
    bool is_block = false;
    std::vector<VdfNode> children{};
};

class VdfParser {
public:
    explicit VdfParser(std::string_view text) : text_(text) {}

    // Parses the top level into a synthetic root node.
    VdfNode parse() {
        VdfNode root;
        root.is_block = true;
        parse_block(root, 0);
        return root;
    }

private:
    void skip_space() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else if (c == '/' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '/') {
                while (pos_ < text_.size() && text_[pos_] != '\n') {
                    ++pos_;
                }
            } else {
                break;
            }
        }
    }

    std::optional<std::string> read_string() {
        skip_space();
        if (pos_ >= text_.size() || text_[pos_] != '"') {
            return std::nullopt;
        }
        ++pos_;
        std::string out;
        while (pos_ < text_.size() && text_[pos_] != '"') {
            char c = text_[pos_++];
            if (c == '\\' && pos_ < text_.size()) {
                const char n = text_[pos_++];
                c = n == 'n' ? '\n' : n == 't' ? '\t' : n;  // \\ -> \, \" -> "
            }
            out += c;
        }
        if (pos_ < text_.size()) {
            ++pos_;  // closing quote
        }
        return out;
    }

    void parse_block(VdfNode& parent, int depth) {
        while (depth < 32) {  // depth limit: a hostile file must not recurse deeply
            skip_space();
            if (pos_ >= text_.size()) {
                return;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                return;
            }
            auto key = read_string();
            if (!key) {
                ++pos_;  // skip a stray character instead of looping forever
                continue;
            }
            VdfNode node;
            node.key = std::move(*key);
            skip_space();
            if (pos_ < text_.size() && text_[pos_] == '{') {
                ++pos_;
                node.is_block = true;
                parse_block(node, depth + 1);
            } else if (auto value = read_string()) {
                node.value = std::move(*value);
            }
            parent.children.push_back(std::move(node));
        }
    }

    std::string_view text_;
    std::size_t pos_ = 0;
};

const VdfNode* find_child(const VdfNode& node, std::string_view key) {
    for (const VdfNode& c : node.children) {
        if (c.key == key) {
            return &c;
        }
    }
    return nullptr;
}

bool all_digits(std::string_view s) {
    return !s.empty() && std::ranges::all_of(s, [](char c) { return c >= '0' && c <= '9'; });
}

// ---- Folders -----------------------------------------------------------------------------------------------------

std::size_t count_lbx(const fs::path& dir) {
    std::error_code ec;
    std::size_t n = 0;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2) && to_upper_ascii(to_utf8(it->path().extension())) == ".LBX") {
            ++n;
        }
    }
    return n;
}

bool is_dir(const fs::path& p) {
    std::error_code ec;
    return fs::is_directory(p, ec);
}

void add_candidate(std::vector<Candidate>& out, Candidate c) {
    c.root = c.root.lexically_normal();  // Steam writes forward slashes in the registry
    if (!is_dir(c.root) || count_lbx(c.root) == 0) {
        OPENMOO2_LOG_DEBUG("content", "skip candidate '{}' ({}): not a folder with *.LBX files", to_utf8(c.root),
                           c.note);
        return;
    }
    std::error_code ec;
    const fs::path canon = fs::weakly_canonical(c.root, ec);
    const bool dup = std::ranges::any_of(out, [&](const Candidate& o) {
        std::error_code e2;
        return fs::weakly_canonical(o.root, e2) == canon;
    });
    if (!dup) {
        out.push_back(std::move(c));
    }
}

std::string read_text_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

#if defined(_WIN32)
std::optional<std::string> registry_string(HKEY root, const wchar_t* key, const wchar_t* value, REGSAM view) {
    HKEY handle = nullptr;
    if (RegOpenKeyExW(root, key, 0, KEY_READ | view, &handle) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    DWORD type = 0;
    DWORD bytes = 0;
    std::optional<std::string> result;
    if (RegQueryValueExW(handle, value, nullptr, &type, nullptr, &bytes) == ERROR_SUCCESS && type == REG_SZ &&
        bytes >= sizeof(wchar_t)) {
        std::wstring wide(bytes / sizeof(wchar_t), L'\0');
        if (RegQueryValueExW(handle, value, nullptr, &type, reinterpret_cast<LPBYTE>(wide.data()), &bytes) ==
            ERROR_SUCCESS) {
            while (!wide.empty() && wide.back() == L'\0') {
                wide.pop_back();
            }
            result = to_utf8(fs::path(wide));
        }
    }
    RegCloseKey(handle);
    return result;
}
#endif

}  // namespace

std::string_view to_string(SourceKind kind) noexcept {
    switch (kind) {
        case SourceKind::gog:
            return "gog";
        case SourceKind::steam:
            return "steam";
        case SourceKind::folder:
            return "folder";
    }
    return "folder";
}

std::vector<fs::path> parse_library_folders(std::string_view vdf) {
    const VdfNode root = VdfParser(vdf).parse();
    const VdfNode* libs = find_child(root, "libraryfolders");
    if (libs == nullptr) {
        libs = find_child(root, "LibraryFolders");
    }
    std::vector<fs::path> out;
    if (libs == nullptr) {
        return out;
    }
    for (const VdfNode& entry : libs->children) {
        if (!all_digits(entry.key)) {
            continue;  // "TimeNextStatsReport", "ContentStatsID" in the old format
        }
        if (entry.is_block) {
            if (const VdfNode* p = find_child(entry, "path"); p != nullptr && !p->value.empty()) {
                out.push_back(from_utf8(p->value));
            }
        } else if (!entry.value.empty()) {
            out.push_back(from_utf8(entry.value));
        }
    }
    return out;
}

std::optional<SteamAppManifest> parse_app_manifest(std::string_view acf) {
    const VdfNode root = VdfParser(acf).parse();
    const VdfNode* state = find_child(root, "AppState");
    if (state == nullptr) {
        return std::nullopt;
    }
    SteamAppManifest m;
    if (const VdfNode* n = find_child(*state, "installdir")) {
        m.installdir = n->value;
    }
    if (const VdfNode* n = find_child(*state, "buildid")) {
        m.buildid = n->value;
    }
    if (const VdfNode* n = find_child(*state, "name")) {
        m.name = n->value;
    }
    if (m.installdir.empty()) {
        return std::nullopt;
    }
    return m;
}

Locations system_locations() {
    Locations where;
#if defined(_WIN32)
    // GOG: the 32-bit registry view; Steam: current user, then the machine-wide key.
    if (auto p = registry_string(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\GOG.com\\Games\\1207661633", L"path",
                                 KEY_WOW64_32KEY)) {
        where.gog_game_dirs.push_back(from_utf8(*p));
    }
    if (auto p = registry_string(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", 0)) {
        where.steam_roots.push_back(from_utf8(*p));
    }
    if (auto p = registry_string(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath",
                                 KEY_WOW64_32KEY)) {
        where.steam_roots.push_back(from_utf8(*p));
    }
#else
    const std::string home_text = environment_variable("HOME");
    if (!home_text.empty()) {
        const fs::path home(home_text);
        where.steam_roots.push_back(home / ".steam" / "steam");
        where.steam_roots.push_back(home / ".local" / "share" / "Steam");
        where.steam_roots.push_back(home / ".var" / "app" / "com.valvesoftware.Steam" / ".local" / "share" / "Steam");
#if defined(__APPLE__)
        where.steam_roots.push_back(home / "Library" / "Application Support" / "Steam");
#endif
    }
#endif
    return where;
}

std::vector<Candidate> discover_sources(const Locations& where) {
    OPENMOO2_LOG_SCOPE("content::discover_sources", "gog={} steam={}", where.gog_game_dirs.size(),
                       where.steam_roots.size());
    std::vector<Candidate> out;
    for (const fs::path& dir : where.gog_game_dirs) {
        add_candidate(out, {SourceKind::gog, dir, "GOG registry entry"});
    }
    for (const fs::path& steam : where.steam_roots) {
        std::vector<fs::path> libraries{steam};
        for (fs::path& lib : parse_library_folders(read_text_file(steam / "steamapps" / "libraryfolders.vdf"))) {
            libraries.push_back(std::move(lib));
        }
        for (const fs::path& lib : libraries) {
            const fs::path steamapps = lib / "steamapps";
            const auto manifest =
                parse_app_manifest(read_text_file(steamapps / std::format("appmanifest_{}.acf", kSteamAppId)));
            if (manifest) {
                add_candidate(out, {SourceKind::steam, steamapps / "common" / from_utf8(manifest->installdir),
                                    std::format("Steam library '{}', build {}", to_utf8(lib), manifest->buildid)});
            }
        }
    }
    return out;
}

fs::path find_data_root(const fs::path& given) {
    std::error_code ec;
    if (fs::is_regular_file(given, ec)) {
        const std::string ext = to_upper_ascii(to_utf8(given.extension()));
        if (ext == ".ISO" || ext == ".BIN" || ext == ".CUE" || ext == ".IMG" || ext == ".CCD" || ext == ".MDF") {
            throw ImportError("disc-image-unsupported",
                              std::format("'{}' is a disc image; importing from disc images is not supported yet: "
                                          "copy the files of the disc into a folder and give that folder",
                                          to_utf8(given)));
        }
        throw ImportError("source-not-found", std::format("'{}' is a file; give the game folder (the one with the "
                                                          "*.LBX files)",
                                                          to_utf8(given)));
    }
    if (!fs::is_directory(given, ec)) {
        throw ImportError("source-not-found", std::format("source folder '{}' does not exist", to_utf8(given)));
    }
    constexpr std::size_t kEnough = 20;
    constexpr int kMaxDepth = 3;
    // Breadth first: the first folder with enough files wins, otherwise the one with the most.
    std::vector<fs::path> level{given};
    fs::path best;
    std::size_t best_count = 0;
    for (int depth = 0; depth <= kMaxDepth && !level.empty(); ++depth) {
        std::vector<fs::path> next;
        for (const fs::path& dir : level) {
            const std::size_t n = count_lbx(dir);
            if (n >= kEnough) {
                return dir;
            }
            if (n > best_count) {
                best = dir;
                best_count = n;
            }
            if (depth == kMaxDepth) {
                continue;
            }
            std::error_code e2;
            for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, e2), end;
                 !e2 && it != end; it.increment(e2)) {
                std::error_code e3;
                if (it->is_directory(e3)) {
                    next.push_back(it->path());
                }
            }
        }
        level = std::move(next);
    }
    if (best_count == 0) {
        throw ImportError("no-game-data", std::format("no *.LBX game data files found in '{}' or its sub folders "
                                                      "(3 levels)",
                                                      to_utf8(given)));
    }
    return best;
}

}  // namespace openmoo2::content
