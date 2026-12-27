// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which edition a folder of game files is: sizes, archive layout and SHA-256 against our table of known files.
#include "openmoo2/content/edition.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>

#include "openmoo2/content/data_language.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/formats/lbx.hpp"

namespace openmoo2::content {
namespace {

// Row types of the generated table (edition_table.inc): a bit of `mask` per profile that holds the file.
struct ProfileRow {
    std::string_view id, label, language, english_texts;
    bool pre_131;
    std::string_view patched_from;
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

// See needed_files().
constexpr std::array<std::string_view, 56> kNeededFiles{
    "BILLTEXT.LBX", "BLDG0.LBX",    "BLDG1.LBX",    "BLDG2.LBX",    "BLDG3.LBX",    "BLDG4.LBX",    "BUFFER0.LBX",
    "CMBTPLNT.LBX", "CMBTSFX.LBX",  "COLBLDG.LBX",  "COLONY.LBX",   "COLONY2.LBX",  "COLPUPS.LBX",  "COLROADS.LBX",
    "COLSUM.LBX",   "COLSYSDI.LBX", "COLVEGGI.LBX", "CONFIRM.LBX",  "CREDITS.LBX",  "ESTRINGS.LBX", "EVENTMSE.LBX",
    "FLEET.LBX",    "FONTS.LBX",    "GAME.LBX",     "GSTAR.LBX",    "HELP.LBX",     "HERODATA.LBX", "HESTRNGS.LBX",
    "INBOX.LBX",    "JIMTEXT2.LBX", "KENTEXT.LBX",  "KENTEXT1.LBX", "MAINMENU.LBX", "NEWGAME.LBX",  "OFFICER.LBX",
    "PATCH13.LBX",  "PLANETS.LBX",  "PLNTSUM.LBX",  "RACEICON.LBX", "RACENAME.LBX", "RACEOPT.LBX",  "RACES.LBX",
    "RACESEL.LBX",  "RACESTUF.LBX", "REFITPUP.LBX", "RSTRING0.LBX", "SCIENCE.LBX",  "SHIPNAME.LBX", "SHIPS.LBX",
    "SPHERSFX.LBX", "STARBG.LBX",   "STARNAME.LBX", "TECHNAME.LBX", "TECHSEL.LBX",  "TEXTBOX.LBX",  "WARNING.LBX"};
// The files that came with version 1.3: an older game has none of them.
constexpr std::array<std::string_view, 7> kLaterFiles{"ESTRINGS.LBX", "HESTRNGS.LBX", "KENTEXT1.LBX", "JIMTEXT2.LBX",
                                                      "RSTRING0.LBX", "BILLTEX2.LBX", "PATCH13.LBX"};
// See late_files_missing(); the texts of the audiences are added by language.
constexpr std::array<LateFile, 24> kLateFiles{
    {{"SR_R0_SC.LBX", LateUse::research}, {"SR_R1_SC.LBX", LateUse::research}, {"SR_R2_SC.LBX", LateUse::research},
     {"SR_R3_SC.LBX", LateUse::research}, {"SR_R4_SC.LBX", LateUse::research}, {"SR_R5_SC.LBX", LateUse::research},
     {"SR_R6_SC.LBX", LateUse::research}, {"SR_R7_SC.LBX", LateUse::research}, {"SR_R8_SC.LBX", LateUse::research},
     {"SR_R9_SC.LBX", LateUse::research}, {"SR_RA_SC.LBX", LateUse::research}, {"SR_RB_SC.LBX", LateUse::research},
     {"SR_RC_SC.LBX", LateUse::research}, {"BEAMS.LBX", LateUse::battle},      {"CMBTFGTR.LBX", LateUse::battle},
     {"CMBTMISL.LBX", LateUse::battle},   {"CMBTSHP.LBX", LateUse::battle},    {"COMBAT.LBX", LateUse::battle},
     {"DESIGN.LBX", LateUse::design},     {"DIPLOMAT.LBX", LateUse::audience}, {"FIREPTS.LBX", LateUse::battle},
     {"JIMTEXT.LBX", LateUse::audience},  {"TECHDESC.LBX", LateUse::design},   {"COUNCIL.LBX", LateUse::council}}};
constexpr std::array<std::string_view, 6> kEnglishTextFiles{"HESTRNGS.LBX", "HELP.LBX",    "IFONTS.LBX",
                                                            "WARNING.LBX",  "INSTALL.LBX", "FILEDATA.LBX"};

// German text files whose contents differ between 1.30 and 1.31, and the profiles that hold the official 1.31 ones
// (the German digital data and the German 1.31 patch, issue #63).
constexpr std::array<std::string_view, 2> kGermanTextFiles{"HGSTRNGS.LBX", "GER_HELP.LBX"};
constexpr std::array<std::string_view, 2> kGerman131Profiles{"digital-1.31-de", "patch-1.31-de"};

// Share of equal files from which an edition counts as close or incomplete.
constexpr double kCloseFraction = 0.9;

// Known builds of the community patch's executable (name ORION150.EXE).
constexpr std::array<std::pair<std::string_view, std::string_view>, 1> kPatchExes{{
    {"0b645983826f82e542b430522d31011deb400636f34b0dd2349f02b610cddcfb", "1.51"},
}};

// Looks for the patch add-on next to the data; fills the community_patch* fields of `d`.
void detect_community_patch(Detection& d, const std::filesystem::path& exe) {
    d.community_patch = "1.50";
    d.community_patch_build = "unknown";
    const std::string digest = hash_file(exe);
    for (const auto& [sha, build] : kPatchExes) {
        if (sha == digest) {
            d.community_patch_build = std::string(build);
        }
    }
    std::error_code ec;
    for (std::filesystem::directory_iterator it(d.data_root, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        std::error_code e2;
        if (!entry.is_directory(e2) || to_upper_ascii(to_utf8(entry.path().filename())) != "150") {
            continue;
        }
        for (std::filesystem::directory_iterator sub_it(entry.path(), e2); !e2 && sub_it != end; sub_it.increment(e2)) {
            const auto& sub = *sub_it;
            std::error_code e3;
            const std::string n = to_upper_ascii(to_utf8(sub.path().filename()));
            if (n == "ENABLE.CFG" && sub.is_regular_file(e3)) {
                d.community_patch_folder = true;
            } else if (n == "LBX" && sub.is_directory(e3)) {
                for (std::filesystem::recursive_directory_iterator f_it(sub.path(), e3), f_end; !e3 && f_it != f_end;
                     f_it.increment(e3)) {
                    const auto& f = *f_it;
                    std::error_code e4;
                    if (f.is_regular_file(e4) && to_upper_ascii(to_utf8(f.path().filename())).ends_with(".LBX")) {
                        ++d.community_patch_lbx;
                    }
                }
            }
        }
    }
    OPENMOO2_LOG_DEBUG("content", "community patch {} build '{}': enabled folder {}, {} extra LBX files",
                       d.community_patch, d.community_patch_build, d.community_patch_folder, d.community_patch_lbx);
}

}  // namespace

const EditionTable& builtin_edition_table() {
    static const EditionTable table = [] {
        EditionTable t;
        for (const ProfileRow& p : kProfileRows) {
            t.profiles.push_back({std::string(p.id), std::string(p.label), std::string(p.language),
                                  std::string(p.english_texts), p.pre_131, std::string(p.patched_from)});
        }
        for (const FileRow& f : kFileRows) {
            t.files.push_back({std::string(f.name), f.size, std::string(f.sha256), f.mask});
        }
        return t;
    }();
    return table;
}

std::span<const std::string_view> english_text_files() noexcept {
    return kEnglishTextFiles;
}

bool is_english_131_text(const EditionTable& table, std::string_view name, std::string_view sha256) {
    for (const KnownFile& f : table.files) {
        if (f.name != name || f.sha256 != sha256) {
            continue;
        }
        for (std::size_t p = 0; p < table.profiles.size() && p < 32; ++p) {
            // A patched older copy keeps some of its own text files: those are not official 1.31 ones by themselves.
            if (((f.mask >> p) & 1U) != 0 && table.profiles[p].english_texts == "1.31" &&
                table.profiles[p].patched_from.empty()) {
                return true;
            }
        }
    }
    return false;
}

std::span<const std::string_view> german_text_files() noexcept {
    return kGermanTextFiles;
}

bool is_german_131_text(const EditionTable& table, std::string_view name, std::string_view sha256) {
    // Only the German text files: the German 1.31 edition still carries the 1.30 English ones (#628).
    if (std::ranges::find(kGermanTextFiles, name) == kGermanTextFiles.end()) {
        return false;
    }
    for (const KnownFile& f : table.files) {
        if (f.name != name || f.sha256 != sha256) {
            continue;
        }
        for (std::size_t p = 0; p < table.profiles.size() && p < 32; ++p) {
            if (((f.mask >> p) & 1U) != 0 &&
                std::ranges::find(kGerman131Profiles, table.profiles[p].id) != kGerman131Profiles.end()) {
                return true;
            }
        }
    }
    return false;
}

bool is_official_131_text(const EditionTable& table, std::string_view name, std::string_view sha256) {
    return is_english_131_text(table, name, sha256) || is_german_131_text(table, name, sha256);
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
        throw ImportError("io-error", std::format("cannot open '{}' for reading", to_utf8(path)), "open-read",
                          {to_utf8(path)});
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
        throw ImportError("io-error", std::format("read error in '{}' after {} bytes", to_utf8(path), h.size()),
                          "read-error", {to_utf8(path), std::to_string(h.size())});
    }
    return to_hex(h.finish());
}

namespace {

// Index of a profile by its id.
std::optional<std::size_t> profile_index(const EditionTable& table, std::string_view id) {
    for (std::size_t i = 0; i < table.profiles.size(); ++i) {
        if (table.profiles[i].id == id) {
            return i;
        }
    }
    return std::nullopt;
}

// Older data (issue #39): which of its files differ from the official 1.31 data, and which files an English 1.31 game
// has that it lacks. The hashes of files whose size matches no known variant are empty and count as different.
void report_against_131(const EditionTable& table, Detection& d,
                        const std::unordered_map<std::string, std::uint32_t>& name_mask) {
    const auto ref = profile_index(table, kReferenceProfile);
    const auto english = profile_index(table, kEnglishInstallProfile);
    if (!ref || !english) {
        return;  // a test table without those profiles
    }
    std::set<std::string> have;
    for (const SourceFile& f : d.files) {
        have.insert(f.name);
        bool equal = false;
        bool in_reference = false;
        for (const KnownFile& k : table.files) {
            if (k.name == f.name && ((k.mask >> *ref) & 1U) != 0) {
                in_reference = true;
                equal = equal || k.sha256 == f.sha256;
            }
        }
        if (in_reference && !equal) {
            d.differs_from_131.push_back(f.name);
        }
    }
    for (const auto& [name, mask] : name_mask) {
        if (((mask >> *english) & 1U) != 0 && !have.contains(name)) {
            d.missing_for_131.push_back(name);
        }
    }
    std::ranges::sort(d.missing_for_131);
    OPENMOO2_LOG_DEBUG("content", "against 1.31: {} files differ, {} missing", d.differs_from_131.size(),
                       d.missing_for_131.size());
}

}  // namespace

Detection detect(const std::filesystem::path& data_root, const EditionTable& table, const ProgressFn& progress,
                 const FileFn& on_file) {
    OPENMOO2_LOG_SCOPE("content::detect", "root={}", to_utf8(data_root));
    // The files of the folder by upper-case name.
    Detection d;
    d.data_root = data_root;

    std::error_code ec;
    const auto check_listing = [&] {  // at the start and after the last entry
        if (ec) {
            throw ImportError("source-not-found",
                              std::format("cannot read folder '{}': {}", to_utf8(data_root), ec.message()),
                              "folder-unreadable", {to_utf8(data_root), ec.message()});
        }
    };
    std::filesystem::directory_iterator it(data_root, ec);
    check_listing();
    std::map<std::string, SourceFile> by_name;
    std::optional<std::filesystem::path> patch_exe;
    for (const std::filesystem::directory_iterator end; !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        std::error_code e2;
        if (!entry.is_regular_file(e2)) {
            continue;
        }
        const std::string name = to_upper_ascii(listed_name(entry.path()).value_or(""));
        if (name == "ORION150.EXE") {
            patch_exe = entry.path();
        }
        if (!name.ends_with(".LBX")) {
            continue;
        }
        const auto size = static_cast<std::uint64_t>(entry.file_size(e2));
        if (e2) {
            throw ImportError("io-error",
                              std::format("cannot get the size of '{}': {}", to_utf8(entry.path()), e2.message()),
                              "size-unknown", {to_utf8(entry.path()), e2.message()});
        }
        const auto [pos, inserted] = by_name.try_emplace(name, SourceFile{name, entry.path(), size, "", false});
        if (!inserted) {
            throw ImportError("no-game-data",
                              std::format("two files differ only in letter case: '{}' and '{}'",
                                          to_utf8(pos->second.path), to_utf8(entry.path())),
                              "case-clash", {to_utf8(pos->second.path), to_utf8(entry.path())});
        }
    }
    check_listing();
    if (by_name.empty()) {
        throw ImportError("no-game-data", std::format("no *.LBX files in '{}'", to_utf8(data_root)), "no-lbx-in",
                          {to_utf8(data_root)});
    }

    if (patch_exe) {
        detect_community_patch(d, *patch_exe);
    }

    // name -> indices of the table rows
    std::unordered_map<std::string, std::vector<std::size_t>> rows_by_name;
    for (std::size_t i = 0; i < table.files.size(); ++i) {
        rows_by_name[table.files[i].name].push_back(i);
    }

    std::size_t done = 0;
    std::vector<SourceFile> files;
    for (auto& [name, file] : by_name) {
        if (on_file) {
            on_file(name);
        }
        // The structure first (header and offset table only): a cut-off archive is damaged, not another version.
        if (const auto layout = formats::check_lbx_layout(file.path); !layout) {
            file.damage_code = std::string(formats::to_string(layout.error().code));
            file.damage = layout.error().message;
            OPENMOO2_LOG_INFO("content", "damaged: {}", log::untrusted(file.damage));
        }
        if (const auto rows = rows_by_name.find(name); rows != rows_by_name.end()) {
            const bool size_known =
                std::ranges::any_of(rows->second, [&](std::size_t r) { return table.files[r].size == file.size; });
            if (size_known &&
                file.damage.empty()) {  // hash only files whose size can match: cheap rejection of modded files
                file.sha256 = hash_file(file.path);
            }
        }
        files.push_back(file);
        if (progress) {
            progress("hash", ++done, by_name.size());
        }
    }

    Detection found = identify(data_root, std::move(files), table);
    found.community_patch = d.community_patch;
    found.community_patch_build = d.community_patch_build;
    found.community_patch_folder = d.community_patch_folder;
    found.community_patch_lbx = d.community_patch_lbx;
    OPENMOO2_LOG_INFO("content", "detected '{}' ({}) in {}: {} files", found.edition_id, to_string(found.match),
                      to_utf8(data_root), found.files.size());
    return found;
}

// The edition the files belong to: their names and hashes against every profile of the table.
Detection identify(const std::filesystem::path& data_root, std::vector<SourceFile> files, const EditionTable& table) {
    Detection d;
    d.data_root = data_root;
    if (const auto starts_in = language_of_installed_copy(data_root)) {
        d.original_language = data_language_word(*starts_in).code;
    }
    d.files = std::move(files);
    std::ranges::sort(d.files, [](const SourceFile& a, const SourceFile& b) { return a.name < b.name; });
    // Per name the union of the profile masks, per name and hash the profiles that hold exactly this file.
    std::unordered_map<std::string, std::uint32_t> name_mask;
    std::unordered_map<std::string, std::uint32_t> file_mask;
    for (const KnownFile& k : table.files) {
        name_mask[k.name] |= k.mask;
        file_mask[k.name + '|' + k.sha256] |= k.mask;
    }
    std::vector<std::uint32_t> hash_mask;  // per source file: profiles whose entry equals the file
    for (SourceFile& f : d.files) {
        const auto same = f.sha256.empty() ? file_mask.end() : file_mask.find(f.name + '|' + f.sha256);
        f.known = same != file_mask.end();
        hash_mask.push_back(f.known ? same->second : 0U);
        d.total_bytes += f.size;
    }

    OPENMOO2_LOG_DEBUG("content", "{} LBX files, {} bytes, {} equal to a known one", d.files.size(), d.total_bytes,
                       std::ranges::count_if(d.files, [](const SourceFile& f) { return f.known; }));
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

    // The nearest profile decides the edition when enough files are equal.
    if (!d.scores.empty()) {
        const ProfileScore& best = d.scores.front();
        OPENMOO2_LOG_DEBUG("content", "nearest profile '{}': {} equal, {} different, {} missing, {} extra",
                           table.profiles[best.profile].id, best.matching, best.different, best.missing, best.extra);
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
            d.english_texts = table.profiles[best.profile].english_texts;
            d.pre_131 = table.profiles[best.profile].pre_131;
        }
    }

    if (d.pre_131) {
        report_against_131(table, d, name_mask);
    }

    // Damaged files that the edition needs (those it does not know are only skipped by the importer).
    const std::optional<std::size_t> best_profile = d.match != Match::unknown && !d.scores.empty()
                                                        ? std::optional<std::size_t>(d.scores.front().profile)
                                                        : std::nullopt;
    for (const SourceFile& f : d.files) {
        if (f.damage.empty()) {
            continue;
        }
        const auto nm = name_mask.find(f.name);
        const bool needed = nm != name_mask.end() && (!best_profile || ((nm->second >> *best_profile) & 1U) != 0);
        if (needed) {
            d.damaged.push_back({f.name, f.damage_code, f.damage, f.size});
        }
    }
    // Files nobody can play without; a patch or an incomplete copy is no game anyway. The language is the one the game
    // will start in; another one that lacks something is not offered (languages_to_choose).
    if (d.match == Match::close && !d.is_patch()) {
        const auto there = [&d](std::string_view name) {
            return std::ranges::find(d.files, name, &SourceFile::name) != d.files.end();
        };
        const DataLanguage language =
            language_of_data(there, DataLanguage::automatic, original_language_of(d), computer_language()).language;
        for (const std::string& name : needed_files_missing(there, language)) {
            if (edition_has(table, d.edition_id, name)) {
                d.damaged.push_back({name, std::string{kFileMissing}, std::format("{} is missing", name), 0});
            }
        }
    }

    for (const auto& [table_name, lang] : kLanguageTables) {
        if (std::ranges::any_of(d.files, [&](const SourceFile& f) { return f.name == table_name; })) {
            d.languages.emplace_back(lang);
        }
    }
    return d;
}

std::span<const std::string_view> needed_files() noexcept {
    return kNeededFiles;
}

namespace {

// The files that another language has in place of (language_files() names its own).
constexpr std::array<std::string_view, 6> kEnglish{"ESTRINGS.LBX", "HESTRNGS.LBX", "RSTRING0.LBX",
                                                   "HELP.LBX",     "HERODATA.LBX", "EVENTMSE.LBX"};

}  // namespace

std::vector<std::string> needed_files_missing(const HasFile& there, DataLanguage language) {
    const auto holds = [](const auto& names, std::string_view name) {
        return std::ranges::find(names, name) != names.end();
    };
    const bool later = !lacks_version_13_files(there);
    const bool english = language == DataLanguage::english;
    std::vector<std::string> out;
    for (const std::string_view name : needed_files()) {
        const bool expected = (later || !holds(kLaterFiles, name)) && (english || !holds(kEnglish, name));
        if (expected && !there(name)) {
            out.emplace_back(name);
        }
    }
    if (!english) {
        const LanguageFiles& own = language_files(language);
        for (const std::string_view name :
             {own.h_strings, own.others[0], own.others[1], own.others[2], own.e_strings}) {
            if (!there(name)) {
                out.emplace_back(name);
            }
        }
    }
    return out;
}

bool lacks_version_13_files(const HasFile& there) {
    return std::ranges::none_of(kLaterFiles, there);
}

bool unplayable_version(const Detection& detection) {
    return detection.pre_131 && (detection.english_texts == "1.1" || detection.english_texts == "1.2") &&
           lacks_version_13_files([&detection](std::string_view name) {
               return std::ranges::find(detection.files, name, &SourceFile::name) != detection.files.end();
           });
}

bool older_than_playable(const HasFile& there) {
    return lacks_version_13_files(there) &&
           needed_files_missing(there, DataLanguage::english).size() * 2 <= needed_files().size();
}

std::optional<DataLanguage> original_language_of(const Detection& detection) {
    if (const auto own = data_language_of(detection.original_language)) {
        return own;
    }
    return detection.importable() ? data_language_of(detection.language_hint) : std::nullopt;
}

bool original_language_known(const EditionTable& table, const Detection& detection) {
    const auto p = profile_index(table, detection.edition_id);
    return data_language_of(detection.original_language) ||
           (original_language_of(detection) && p && table.profiles[*p].patched_from.empty());
}

static_assert(kLateFiles.size() + 1 == kLateFileCount);

std::vector<LateFile> late_files_missing(const HasFile& there, DataLanguage language) {
    std::vector<LateFile> out;
    std::ranges::copy_if(kLateFiles, std::back_inserter(out), [&there](const LateFile& f) { return !there(f.name); });
    const std::string_view talk = language_files(language).audience;
    if (!there(talk)) {
        out.push_back({talk, LateUse::audience});
    }
    return out;
}

bool edition_has(const EditionTable& table, std::string_view id, std::string_view name) {
    const auto p = profile_index(table, id);
    return p && std::ranges::any_of(table.files,
                                    [&](const KnownFile& k) { return k.name == name && ((k.mask >> *p) & 1U) != 0; });
}

namespace {

// The files of a patch that the source lacks or holds in another version.
std::vector<std::string> wrong_files(const EditionTable& table, std::size_t patch, const Detection& source,
                                     std::size_t& of) {
    std::vector<std::string> wrong;
    of = 0;
    for (const KnownFile& k : table.files) {
        if (((k.mask >> patch) & 1U) == 0) {
            continue;
        }
        ++of;
        if (!std::ranges::any_of(source.files,
                                 [&](const SourceFile& f) { return f.name == k.name && f.sha256 == k.sha256; })) {
            wrong.push_back(k.name);
        }
    }
    std::ranges::sort(wrong);
    return wrong;
}

constexpr std::string_view kPatchPrefix = "patch-";

}  // namespace

std::vector<PatchCheck> check_patches(const EditionTable& table, const Detection& source) {
    std::vector<PatchCheck> complete;
    std::optional<PatchCheck> nearest;
    std::size_t nearest_equal = 0;
    for (std::size_t p = 0; p < table.profiles.size(); ++p) {
        const EditionProfile& profile = table.profiles[p];
        if (!profile.id.starts_with(kPatchPrefix)) {
            continue;
        }
        std::size_t of = 0;
        PatchCheck check{profile.id, profile.label, profile.language_hint, wrong_files(table, p, source, of)};
        const std::size_t equal = of - check.wrong.size();
        // A whole game holds the patch's files too, among many others: that is no patch.
        if (source.files.size() > 2 * of || 2 * equal < of || equal == 0) {
            continue;
        }
        if (check.complete()) {
            complete.push_back(std::move(check));
        } else if (equal > nearest_equal) {
            nearest = std::move(check);
            nearest_equal = equal;
        }
    }
    if (complete.empty() && nearest) {
        complete.push_back(std::move(*nearest));
    }
    OPENMOO2_LOG_TRACE("content", "{} official patches in {}", complete.size(), log::path_str(source.data_root));
    return complete;
}

bool older_origin(const EditionTable& table, const Detection& game) {
    const auto p = profile_index(table, game.edition_id);
    return p && (table.profiles[*p].pre_131 || !table.profiles[*p].patched_from.empty());
}

std::vector<std::string> wanted_patches(const EditionTable& table, const Detection& game) {
    std::vector<std::string> out;
    if (!game.importable() || !older_origin(table, game)) {
        return out;
    }
    for (std::size_t p = 0; p < table.profiles.size(); ++p) {
        const EditionProfile& profile = table.profiles[p];
        if (!profile.id.starts_with(kPatchPrefix) ||
            (profile.language_hint != "en" &&
             std::ranges::find(game.languages, profile.language_hint) == game.languages.end())) {
            continue;
        }
        std::size_t of = 0;
        if (!wrong_files(table, p, game, of).empty()) {
            out.push_back(profile.language_hint);
        }
    }
    return out;
}

}  // namespace openmoo2::content
