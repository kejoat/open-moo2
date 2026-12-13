#include "openmoo2/content/edition.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <map>
#include <unordered_map>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2::content {
namespace {

struct ProfileRow {
    std::string_view id, label, language;
};
struct FileRow {
    std::string_view name;
    std::uint64_t size;
    std::string_view sha256;
    std::uint32_t mask;
};
#include "edition_table.inc"

// Text sets: the string table of each language (all editions that carry the language have it).
constexpr std::array<std::pair<std::string_view, std::string_view>, 5> kLanguageTables{{
    {"HESTRNGS.LBX", "en"},
    {"HGSTRNGS.LBX", "de"},
    {"HFSTRNGS.LBX", "fr"},
    {"HISTRNGS.LBX", "it"},
    {"HSSTRNGS.LBX", "es"},
}};

constexpr double kCloseFraction = 0.9;

}  // namespace

const EditionTable& builtin_edition_table() {
    static const EditionTable table = [] {
        EditionTable t;
        for (const ProfileRow& p : kProfileRows) {
            t.profiles.push_back({std::string(p.id), std::string(p.label), std::string(p.language)});
        }
        for (const FileRow& f : kFileRows) {
            t.files.push_back({std::string(f.name), f.size, std::string(f.sha256), f.mask});
        }
        return t;
    }();
    return table;
}

std::string_view to_string(Match match) noexcept {
    switch (match) {
        case Match::exact:
            return "exact";
        case Match::close:
            return "close";
        case Match::incomplete:
            return "incomplete";
        case Match::unknown:
            return "unknown";
    }
    return "unknown";
}

std::string hash_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw ImportError("io-error", std::format("cannot open '{}' for reading", to_utf8(path)));
    }
    Sha256 h;
    std::vector<char> buffer(1U << 20);
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize got = in.gcount();
        if (got > 0) {
            h.update(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(buffer.data()),
                                                   static_cast<std::size_t>(got)));
        }
    }
    if (!in.eof()) {
        throw ImportError("io-error", std::format("read error in '{}' after {} bytes", to_utf8(path), h.size()));
    }
    return to_hex(h.finish());
}

Detection detect(const std::filesystem::path& data_root, const EditionTable& table, const ProgressFn& progress) {
    OPENMOO2_LOG_SCOPE("content::detect", "root={}", to_utf8(data_root));
    Detection d;
    d.data_root = data_root;

    std::error_code ec;
    std::filesystem::directory_iterator it(data_root, ec);
    if (ec) {
        throw ImportError("source-not-found",
                          std::format("cannot read folder '{}': {}", to_utf8(data_root), ec.message()));
    }
    std::map<std::string, SourceFile> by_name;
    for (const auto& entry : it) {
        std::error_code e2;
        if (!entry.is_regular_file(e2)) {
            continue;
        }
        const std::string name = to_upper_ascii(to_utf8(entry.path().filename()));
        if (name == "ORION150.EXE") {
            d.community_patch = "1.50";
        }
        if (!name.ends_with(".LBX")) {
            continue;
        }
        const auto size = static_cast<std::uint64_t>(entry.file_size(e2));
        if (e2) {
            throw ImportError("io-error", std::format("cannot get the size of '{}': {}", to_utf8(entry.path()),
                                                      e2.message()));
        }
        const auto [pos, inserted] = by_name.try_emplace(name, SourceFile{name, entry.path(), size, "", false});
        if (!inserted) {
            throw ImportError("no-game-data",
                              std::format("two files differ only in letter case: '{}' and '{}'",
                                          to_utf8(pos->second.path), to_utf8(entry.path())));
        }
        d.total_bytes += size;
    }
    if (by_name.empty()) {
        throw ImportError("no-game-data", std::format("no *.LBX files in '{}'", to_utf8(data_root)));
    }

    // name -> indices of the table rows, and the union of the profile masks per name.
    std::unordered_map<std::string, std::vector<std::size_t>> rows_by_name;
    std::unordered_map<std::string, std::uint32_t> name_mask;
    for (std::size_t i = 0; i < table.files.size(); ++i) {
        rows_by_name[table.files[i].name].push_back(i);
        name_mask[table.files[i].name] |= table.files[i].mask;
    }

    std::size_t done = 0;
    std::vector<std::uint32_t> hash_mask;  // per source file: profiles whose entry equals the file
    for (auto& [name, file] : by_name) {
        std::uint32_t mask = 0;
        if (const auto rows = rows_by_name.find(name); rows != rows_by_name.end()) {
            const bool size_known = std::ranges::any_of(
                rows->second, [&](std::size_t r) { return table.files[r].size == file.size; });
            if (size_known) {  // hash only files whose size can match: cheap rejection of modded files
                file.sha256 = hash_file(file.path);
                for (const std::size_t r : rows->second) {
                    if (table.files[r].sha256 == file.sha256) {
                        mask |= table.files[r].mask;
                        file.known = true;
                    }
                }
            }
        }
        hash_mask.push_back(mask);
        d.files.push_back(file);
        if (progress) {
            progress("hash", ++done, by_name.size());
        }
    }

    // Score every profile.
    std::vector<std::size_t> profile_names(table.profiles.size(), 0);
    for (const auto& [name, mask] : name_mask) {
        for (std::size_t p = 0; p < table.profiles.size(); ++p) {
            profile_names[p] += (mask >> p) & 1U;
        }
    }
    for (std::size_t p = 0; p < table.profiles.size(); ++p) {
        ProfileScore s;
        s.profile = p;
        std::size_t present = 0;
        for (std::size_t i = 0; i < d.files.size(); ++i) {
            const auto nm = name_mask.find(d.files[i].name);
            if (nm == name_mask.end() || ((nm->second >> p) & 1U) == 0) {
                ++s.extra;
            } else {
                ++present;
                if (((hash_mask[i] >> p) & 1U) != 0) {
                    ++s.matching;
                } else {
                    ++s.different;
                }
            }
        }
        s.missing = profile_names[p] - present;
        d.scores.push_back(s);
    }
    std::ranges::stable_sort(d.scores, [](const ProfileScore& a, const ProfileScore& b) {
        return a.distance() != b.distance() ? a.distance() < b.distance() : a.matching > b.matching;
    });

    if (!d.scores.empty()) {
        const ProfileScore& best = d.scores.front();
        const auto n_source = static_cast<double>(d.files.size());
        const auto n_profile = static_cast<double>(profile_names[best.profile]);
        const auto matching = static_cast<double>(best.matching);
        if (best.distance() == 0) {
            d.match = Match::exact;
        } else if (matching >= kCloseFraction * n_source && matching >= kCloseFraction * n_profile) {
            d.match = Match::close;
        } else if (matching >= kCloseFraction * n_source) {
            d.match = Match::incomplete;
        }
        if (d.match != Match::unknown) {
            d.edition_id = table.profiles[best.profile].id;
            d.edition_label = table.profiles[best.profile].label;
            d.language_hint = table.profiles[best.profile].language_hint;
        }
    }

    for (const auto& [table_name, lang] : kLanguageTables) {
        if (by_name.contains(std::string(table_name))) {
            d.languages.emplace_back(lang);
        }
    }
    OPENMOO2_LOG_INFO("content", "detected '{}' ({}) in {}: {} files", d.edition_id, to_string(d.match),
                      to_utf8(data_root), d.files.size());
    return d;
}

}  // namespace openmoo2::content
