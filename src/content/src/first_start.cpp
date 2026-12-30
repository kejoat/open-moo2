// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The first start: portable mode, state of the data folder, discs in drives and the check of a picked source.
#include "openmoo2/content/first_start.hpp"

#include <algorithm>
#include <format>
#include <set>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::content {
namespace fs = std::filesystem;

fs::path portable_root(const fs::path& program_dir) {
    std::error_code ec;
    if (!program_dir.empty() && fs::is_regular_file(program_dir / "portable.txt", ec)) {
        OPENMOO2_LOG_TRACE("content", "portable mode: {}", log::path_str(program_dir));
        return program_dir / "userdata";
    }
    return {};
}

fs::path placed_dir(const fs::path& program_dir, const std::string& appimage, const std::string& appdir) {
    return !appimage.empty() && runs_in_appimage(program_dir, appdir) ? fs::path(appimage).parent_path() : program_dir;
}

fs::path portable_root() {
    return portable_root(
        placed_dir(executable_dir(), environment_variable("APPIMAGE"), environment_variable("APPDIR")));
}

std::vector<std::string> needed_files_missing(const DataFiles& files) {
    return files.error().empty()
               ? needed_files_missing([&files](std::string_view name) { return files.file_path(name).has_value(); },
                                      files.language())
               : std::vector<std::string>{};
}

DataState data_state(const fs::path& dir, bool require_manifest, DataLanguage chosen) {
    DataFiles files(dir);
    files.choose_language(chosen);
    if (!files.error().empty()) {
        return DataState::no_data;
    }
    std::error_code ec;
    // The mark of a stopped import counts also beside the manifest of the import before it, and in a folder that the
    // settings file names; so does a mixture of two imports.
    const bool stopped = fs::exists(dir / kUnfinishedName, ec) || earlier_files_wait(dir);
    if (!stopped && (!require_manifest || fs::is_regular_file(dir / kManifestName, ec))) {
        // Only an imported game can be given the patch on the import screen; an installed game that the settings name
        // is told so instead of a menu (#1799).
        if (fs::is_regular_file(dir / kManifestName, ec) && older_than_playable(files)) {
            return DataState::outdated;
        }
        // A folder that lacks most of them is something else: the start says what it lacks instead of a menu.
        const std::size_t missing = needed_files_missing(files).size();
        return missing == 0 || missing * 2 > needed_files().size() ? DataState::usable : DataState::incomplete;
    }
    OPENMOO2_LOG_DEBUG("content", "{}: no manifest, the mark of a stopped import or a mixture: unfinished", log::path_str(dir));
    return DataState::unfinished;
}

bool older_than_playable(const DataFiles& files) {
    return older_than_playable([&files](std::string_view name) { return files.file_path(name).has_value(); });
}

std::vector<Candidate> drives_among(const std::vector<fs::path>& mounts, const FileFn& on_folder) {
    std::vector<Candidate> found;
    for (const fs::path& mount : mounts) {
        try {
            (void)find_data_root(mount, on_folder);
        } catch (const ImportError& e) {
            if (e.code() == "cancelled") {
                throw;
            }
            continue;  // not a game
        }
        found.push_back({SourceKind::folder, mount, "disc or drive"});
    }
    return found;
}

std::vector<fs::path> mounts_below(const std::vector<fs::path>& parents) {
    std::vector<fs::path> mounts;
    for (const fs::path& parent : parents) {
        std::error_code ec;
        for (fs::directory_iterator it(parent, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            // The user's own folder below /media is a parent itself, no disc.
            if (it->is_directory(e2) && std::ranges::find(parents, it->path()) == parents.end()) {
                mounts.push_back(it->path());
            }
        }
    }
    return mounts;
}

std::vector<Candidate> discover_drives(const FileFn& on_folder) {
    std::vector<fs::path> mounts;
#if defined(_WIN32)
    const DWORD letters = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if ((letters & (1U << i)) == 0) {
            continue;
        }
        const wchar_t root[] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', 0};
        if (GetDriveTypeW(root) != DRIVE_CDROM) {
            continue;
        }
        // A drive without a disc has no volume information.
        if (GetVolumeInformationW(root, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0) == 0) {
            continue;
        }
        mounts.emplace_back(root);
    }
#else
    std::vector<fs::path> parents;
#if defined(__APPLE__)
    parents.emplace_back("/Volumes");
#else
    const std::string user = environment_variable("USER");
    parents.emplace_back("/media");
    parents.emplace_back("/run/media");
    if (!user.empty()) {
        parents.emplace_back(fs::path("/media") / user);
        parents.emplace_back(fs::path("/run/media") / user);
    }
#endif
    mounts = mounts_below(parents);
#endif
    OPENMOO2_LOG_DEBUG("content", "{} drives or mounts to look at", mounts.size());
    return drives_among(mounts, on_folder);
}

// Files of the nearest edition that the source does not have.
std::vector<std::string> missing_files(const EditionTable& table, const Detection& detection) {
    std::set<std::string> have;
    for (const SourceFile& f : detection.files) {
        have.insert(f.name);
    }
    std::vector<std::string> out;
    if (detection.scores.empty()) {
        return out;
    }
    const std::size_t profile = detection.scores.front().profile;
    for (const KnownFile& k : table.files) {
        if (((k.mask >> profile) & 1U) != 0 && !have.contains(k.name) && std::ranges::find(out, k.name) == out.end()) {
            out.push_back(k.name);
        }
    }
    std::ranges::sort(out);
    return out;
}

std::optional<Candidate> earlier_import(const fs::path& data_dir, const EditionTable& table) {
    std::error_code ec;
    if (!fs::is_regular_file(data_dir / std::string(kManifestName), ec) || earlier_files_wait(data_dir)) {
        return std::nullopt;  // a mixture of two is no game to lay a patch over
    }
    try {
        Detection d;
        d.edition_id = read_manifest(data_dir).edition_id;
        if (older_origin(table, d)) {
            return Candidate{SourceKind::imported, data_dir, "imported earlier"};
        }
    } catch (const ImportError& e) {
        OPENMOO2_LOG_DEBUG("content", "no earlier import to offer: {}", log::untrusted(e.what()));
    }
    return std::nullopt;
}

SourceCheck check_source(const Candidate& source, const EditionTable& table, const PrepareOptions& options) {
    SourceCheck out;
    out.source = source;
    out.label = to_utf8(source.root);
    try {
        PreparedSource prepared = prepare_source(source.root, options);
        out.label = prepared.label;
        out.detection = detect(prepared.root, table, options.progress, options.on_file);
        out.prepared = std::make_shared<PreparedSource>(std::move(prepared));
        out.readable = true;
        out.missing = missing_files(table, out.detection);
        out.patches = check_patches(table, out.detection);
        out.wanted_patches = wanted_patches(table, out.detection);
    } catch (const ImportError& e) {
        out.error_code = e.code();
        out.error = e.what();
        out.error_message = e.message();
        OPENMOO2_LOG_INFO("content", "source '{}' not usable: {}", log::untrusted(out.label), log::untrusted(e.what()));
    } catch (const std::exception& e) {
        out.error_code = "io-error";
        out.error = fitting(e.what());
        out.error_message = {"", {}, out.error};
        OPENMOO2_LOG_WARN("content", "source '{}': {}", log::untrusted(out.label), log::untrusted(e.what()));
    }
    return out;
}

}  // namespace openmoo2::content
