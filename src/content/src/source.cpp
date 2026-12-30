// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finding game data: GOG, Steam, launchers and Wine prefixes, and the data folder inside a given folder.
#include "openmoo2/content/source.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <utility>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"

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

// First child with this key.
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

// *.LBX files directly in a folder.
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

// Keeps a candidate that has game files and is not listed yet.
void add_candidate(std::vector<Candidate>& out, Candidate c) {
    c.root = c.root.lexically_normal();  // Steam writes forward slashes in the registry
    log::hide_folder(c.root);            // found by the program itself, so nobody has named it to the log (#1400)
    if (!is_dir(c.root) || count_lbx(c.root) == 0) {
        OPENMOO2_LOG_DEBUG("content", "skip candidate '{}' ({}): not a folder with *.LBX files", log::path_str(c.root),
                           log::untrusted(c.note));
        return;
    }
    std::error_code ec;
    const fs::path canon = fs::weakly_canonical(c.root, ec);
    const bool dup = std::ranges::any_of(out, [&](const Candidate& o) {
        std::error_code e2;
        return fs::weakly_canonical(o.root, e2) == canon;
    });
    if (!dup) {
        OPENMOO2_LOG_DEBUG("content", "candidate {} ({})", log::path_str(c.root), log::untrusted(c.note));
        out.push_back(std::move(c));
    }
}

// A launcher's file as text; empty when it cannot be opened (most of them do not exist).
std::string read_text_file(const fs::path& path) {
    constexpr std::uint64_t kMostBytes = 16ULL * 1024 * 1024;
    auto text = read_file_text(path, kMostBytes);
    if (!text) {
        OPENMOO2_LOG_TRACE("content", "not read: {}: {}", log::path_str(path), text.error().text());
        return {};
    }
    OPENMOO2_LOG_DEBUG("content", "read {} ({} bytes)", log::path_str(path), text->size());
    return std::move(*text);
}

#if defined(_WIN32)
// A string value of the registry.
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

// Sub folders of `dir` (one level), sorted for a stable order.
std::vector<fs::path> sub_dirs(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        std::error_code e2;
        if (it->is_directory(e2)) {
            out.push_back(it->path());
        }
    }
    std::ranges::sort(out);
    return out;
}

// The folder holds the GOG product's info file or is named like the game.
bool is_gog_moo2_folder(const fs::path& dir) {
    std::error_code ec;
    return fs::exists(dir / std::format("goggame-{}.info", kGogProductId), ec) ||
           looks_like_moo2(to_utf8(dir.filename()));
}

// Heroic, Lutris, Wine prefixes and unpack folders (issue #33): all only read.
void discover_unix_gog(const Locations& where, std::vector<Candidate>& out) {
    for (const fs::path& file : where.heroic_installed_files) {
        for (fs::path& p : parse_heroic_installed(read_text_file(file), kGogProductId)) {
            add_candidate(out, {SourceKind::gog, std::move(p), std::format("Heroic ({})", to_utf8(file))});
        }
    }
    for (const fs::path& dir : where.lutris_game_dirs) {
        std::error_code ec;
        std::vector<fs::path> files;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
             it.increment(ec)) {
            std::error_code e2;
            if (it->is_regular_file(e2) && to_upper_ascii(to_utf8(it->path().extension())) == ".YML") {
                files.push_back(it->path());
            }
        }
        std::ranges::sort(files);
        for (const fs::path& file : files) {
            const LutrisGame game = parse_lutris_game(read_text_file(file));
            if (!game.is_moo2) {
                continue;
            }
            for (const fs::path& p : game.paths) {
                // The game folder is the file's folder or one of its parents (".../GOG
                // Games/<game>/DOSBOX/dosbox.exe").
                fs::path cur = p;
                for (int up = 0; up < 4 && !cur.empty() && cur != cur.root_path(); ++up) {
                    add_candidate(out, {SourceKind::gog, cur, std::format("Lutris ({})", to_utf8(file))});
                    cur = cur.parent_path();
                }
            }
        }
    }
    // Wine prefixes, then plain game folders.
    std::vector<fs::path> prefixes = where.wine_prefixes;
    for (const fs::path& parent : where.wine_prefix_parents) {
        for (const fs::path& a : sub_dirs(parent)) {
            prefixes.push_back(a);
            for (const fs::path& b : sub_dirs(a)) {
                prefixes.push_back(b);
            }
        }
    }
    for (const fs::path& prefix : prefixes) {
        std::error_code ec;
        if (!fs::is_directory(prefix / "drive_c", ec)) {
            continue;
        }
        for (const char* base :
             {"GOG Games", "Program Files (x86)/GOG Galaxy/Games", "Program Files/GOG Galaxy/Games"}) {
            for (const fs::path& game : sub_dirs(prefix / "drive_c" / base)) {
                if (is_gog_moo2_folder(game)) {
                    add_candidate(out, {SourceKind::gog, game, std::format("Wine prefix '{}'", to_utf8(prefix))});
                }
            }
        }
    }
    for (const fs::path& parent : where.game_parents) {
        for (const fs::path& game : sub_dirs(parent)) {
            if (is_gog_moo2_folder(game)) {
                add_candidate(out, {SourceKind::gog, game, std::format("game folder '{}'", to_utf8(parent))});
            }
        }
    }
}

}  // namespace

std::string_view to_string(SourceKind kind) noexcept {
    switch (kind) {
        case SourceKind::gog:
            return "gog";
        case SourceKind::steam:
            return "steam";
        case SourceKind::folder:
            return "folder";
        case SourceKind::disc_image:
            return "disc-image";
        case SourceKind::imported:
            return "imported";
        case SourceKind::patch_archive:
            return "patch-archive";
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

Locations unix_locations(const fs::path& home, const UnixEnvironment& env, bool macos) {
    Locations where;
    const fs::path config = env.xdg_config_home.empty() ? home / ".config" : from_utf8(env.xdg_config_home);
    const fs::path data = env.xdg_data_home.empty() ? home / ".local" / "share" : from_utf8(env.xdg_data_home);

    where.steam_roots.push_back(home / ".steam" / "steam");
    where.steam_roots.push_back(data / "Steam");
    where.steam_roots.push_back(home / ".var" / "app" / "com.valvesoftware.Steam" / ".local" / "share" / "Steam");

    where.heroic_installed_files.push_back(config / "heroic" / "gog_store" / "installed.json");
    where.heroic_installed_files.push_back(home / ".var" / "app" / "com.heroicgameslauncher.hgl" / "config" / "heroic" /
                                           "gog_store" / "installed.json");
    where.lutris_game_dirs.push_back(config / "lutris" / "games");
    where.lutris_game_dirs.push_back(home / ".var" / "app" / "net.lutris.Lutris" / "config" / "lutris" / "games");

    if (!env.wineprefix.empty()) {
        where.wine_prefixes.push_back(from_utf8(env.wineprefix));
    }
    where.wine_prefixes.push_back(home / ".wine");
    where.wine_prefix_parents.push_back(home / "Games");  // Lutris: ~/Games/<runner>/<game>
    where.wine_prefix_parents.push_back(data / "wineprefixes");
    where.wine_prefix_parents.push_back(data / "bottles" / "bottles");
    where.wine_prefix_parents.push_back(home / ".var" / "app" / "com.usebottles.bottles" / "data" / "bottles" /
                                        "bottles");
    where.game_parents.push_back(home / "GOG Games");  // innoextract / lgogdownloader style unpack folders
    where.game_parents.push_back(home / "Games");
    where.game_parents.push_back(home / "Games" / "Heroic");  // Heroic's default install folder
    where.game_parents.push_back(home / "Games" / "GOG Games");

    if (macos) {
        const fs::path support = home / "Library" / "Application Support";
        where.steam_roots.push_back(support / "Steam");
        where.heroic_installed_files.push_back(support / "heroic" / "gog_store" / "installed.json");
        where.wine_prefix_parents.push_back(support / "CrossOver" / "Bottles");
        where.wine_prefix_parents.push_back(home / "Library" / "Containers" / "com.isaacmarovitz.Whisky" / "Bottles");
        where.game_parents.push_back(fs::path("/Applications") / "GOG Games");
    }
    return where;
}

bool looks_like_moo2(std::string_view name) {
    std::string n;
    for (const char c : name) {
        if (c != ' ' && c != '-' && c != '_' && c != '.') {
            n += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        }
    }
    const auto has = [&](std::string_view part) { return n.find(part) != std::string::npos; };
    return has("masteroforion2") || has("masteroforionii") || has("orion2") || has("moo2");
}

std::vector<fs::path> parse_heroic_installed(std::string_view json, std::string_view app_id) {
    const auto string_after = [&](std::string_view from, std::string_view key) -> std::optional<std::string> {
        const std::size_t k = from.find(std::format("\"{}\"", key));
        if (k == std::string_view::npos) {
            return std::nullopt;
        }
        std::size_t i = from.find(':', k);
        if (i == std::string_view::npos) {
            return std::nullopt;
        }
        i = from.find('"', i);
        if (i == std::string_view::npos) {
            return std::nullopt;
        }
        std::string out;
        for (++i; i < from.size() && from[i] != '"'; ++i) {
            if (from[i] == '\\' && i + 1 < from.size()) {
                ++i;  // \\ and \/ and \"
            }
            out += from[i];
        }
        return out;
    };
    std::vector<fs::path> out;
    const std::string marker = "\"appName\"";
    std::size_t at = json.find(marker);
    while (at != std::string_view::npos) {
        const std::size_t next = json.find(marker, at + marker.size());
        const std::string_view entry = json.substr(at, next == std::string_view::npos ? next : next - at);
        const auto name = string_after(entry, "appName");
        // "install_path" may stand before "appName" in the same object: look back to the previous '{' too.
        const std::size_t open = json.rfind('{', at);
        const std::string_view whole = json.substr(
            open == std::string_view::npos ? at : open,
            (next == std::string_view::npos ? json.size() : next) - (open == std::string_view::npos ? at : open));
        if (name && *name == app_id) {
            if (const auto path = string_after(whole, "install_path"); path && !path->empty()) {
                out.push_back(from_utf8(*path));
            }
        }
        at = next;
    }
    return out;
}

LutrisGame parse_lutris_game(std::string_view yml) {
    LutrisGame g;
    std::size_t pos = 0;
    while (pos < yml.size()) {
        std::size_t end = yml.find('\n', pos);
        if (end == std::string_view::npos) {
            end = yml.size();
        }
        std::string_view line = yml.substr(pos, end - pos);
        pos = end + 1;
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
            line.remove_prefix(1);
        }
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.remove_suffix(1);
        }
        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        const std::string_view key = line.substr(0, colon);
        std::string_view value = line.substr(colon + 1);
        while (!value.empty() && value.front() == ' ') {
            value.remove_prefix(1);
        }
        if (value.size() >= 2 && (value.front() == '\'' || value.front() == '"') && value.back() == value.front()) {
            value = value.substr(1, value.size() - 2);
        }
        if (value.empty()) {
            continue;
        }
        if (key == "slug" || key == "name") {
            g.is_moo2 = g.is_moo2 || looks_like_moo2(value);
        } else if (key == "service_id") {
            g.is_moo2 = g.is_moo2 || value == kGogProductId;
        } else if (key == "exe" || key == "main_file" || key == "working_dir" || key == "prefix") {
            g.paths.push_back(from_utf8(value));
        }
    }
    return g;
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
        UnixEnvironment env;
        env.xdg_config_home = to_utf8(xdg_folder("XDG_CONFIG_HOME"));
        env.xdg_data_home = to_utf8(xdg_folder("XDG_DATA_HOME"));
        env.wineprefix = environment_variable("WINEPREFIX");
#if defined(__APPLE__)
        where = unix_locations(fs::path(home_text), env, true);
#else
        where = unix_locations(fs::path(home_text), env, false);
#endif
    }
#endif
    OPENMOO2_LOG_TRACE("content", "places to look: {} GOG folders, {} Steam roots, {} Wine prefixes",
                       where.gog_game_dirs.size(), where.steam_roots.size(), where.wine_prefixes.size());
    return where;
}

std::vector<Candidate> discover_sources(const Locations& where) {
    OPENMOO2_LOG_SCOPE("content::discover_sources", "gog={} steam={}", where.gog_game_dirs.size(),
                       where.steam_roots.size());
    std::vector<Candidate> out;
    for (const fs::path& dir : where.gog_game_dirs) {
        add_candidate(out, {SourceKind::gog, dir, "GOG registry entry"});
    }
    discover_unix_gog(where, out);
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
    OPENMOO2_LOG_DEBUG("content", "{} sources found", out.size());
    return out;
}

bool is_disc_image_path(const fs::path& path) {
    const std::string ext = to_upper_ascii(to_utf8(path.extension()));
    return ext == ".ISO" || ext == ".BIN" || ext == ".CUE" || ext == ".IMG" || ext == ".CCD" || ext == ".MDF" ||
           ext == ".MDS";
}

bool is_patch_archive_path(const fs::path& path) {
    return to_upper_ascii(to_utf8(path.extension())) == ".ZIP";
}

fs::path find_data_root(const fs::path& given, const FileFn& on_folder) {
    std::error_code ec;
    if (fs::is_regular_file(given, ec)) {
        throw ImportError("source-not-found",
                          std::format("'{}' is a file; give the game folder (the one with the "
                                      "*.LBX files) or a disc image (ISO, BIN/CUE, IMG/CCD, MDS/MDF)",
                                      to_utf8(given)),
                          "source-is-file", {to_utf8(given)});
    }
    if (!fs::is_directory(given, ec)) {
        throw ImportError("source-not-found", std::format("source folder '{}' does not exist", to_utf8(given)),
                          "folder-missing", {to_utf8(given)});
    }
    {  // A folder that cannot be listed (no right to read it) is not "a folder without game files".
        std::error_code listing;
        const fs::directory_iterator probe(given, listing);
        if (listing) {
            throw ImportError("source-not-found",
                              std::format("cannot read the folder '{}': {}", to_utf8(given), listing.message()),
                              "folder-unreadable", {to_utf8(given), listing.message()});
        }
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
            if (on_folder) {
                on_folder(to_utf8(dir));
            }
            const std::size_t n = count_lbx(dir);
            if (n >= kEnough) {
                OPENMOO2_LOG_DEBUG("content", "data folder {} ({} LBX files)", log::path_str(dir), n);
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
        throw ImportError("no-game-data",
                          std::format("no *.LBX game data files found in '{}' or its sub folders "
                                      "(3 levels)",
                                      to_utf8(given)),
                          "no-lbx-found", {to_utf8(given)});
    }
    OPENMOO2_LOG_DEBUG("content", "data folder {} (the most LBX files found: {})", log::path_str(best), best_count);
    return best;
}

}  // namespace openmoo2::content
