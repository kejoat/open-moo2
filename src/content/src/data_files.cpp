// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The archives of the data folder, opened on first use and kept.
#include "openmoo2/content/data_files.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>

#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::content {

namespace fs = std::filesystem;

namespace {

// A missing archive is told once per run and folder, in the small log too (module "data"): every picture of it asks.
void report_missing(const fs::path& dir, const std::string& name) {
    static std::mutex mutex;
    static std::set<std::string> told;
    const std::scoped_lock lock{mutex};
    if (told.insert(to_utf8(dir) + '/' + name).second) {
        OPENMOO2_LOG_WARN("data", "data file {} is not in the data folder; what needs it is left out",
                          log::untrusted(name));
    }
}

// How long to wait before a file that could not be read is tried once more (a virus scanner or a copy program holds it
// for a moment), and for how long after that the same file is not waited for again: the pictures ask at every drawing.
constexpr std::chrono::milliseconds kSecondTryAfter{150};
constexpr std::chrono::seconds kNoWaitFor{5};

}  // namespace

DataFiles::DataFiles(fs::path dir) : dir_(std::move(dir)) {
    log::hide_folder(dir_);
    std::error_code ec;
    for (fs::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (!it->is_regular_file(ec2)) {
            continue;
        }
        std::string name = to_upper_ascii(listed_name(it->path()).value_or(""));
        if (name.size() > 4 && name.ends_with(".LBX")) {
            paths_.emplace(std::move(name), it->path());
        }
    }
    if (ec) {
        error_ = std::format("cannot read the data folder '{}': {}", to_utf8(dir_), ec.message());
    } else if (paths_.empty()) {
        error_ =
            std::format("no *.LBX files in '{}' (import your game first: openmoo2-tool import run)", to_utf8(dir_));
    }
    if (!error_.empty()) {
        OPENMOO2_LOG_WARN("content", "{}", error_);
    } else {
        OPENMOO2_LOG_INFO("content", "data folder '{}': {} archives", log::path_str(dir_), paths_.size());
    }
}

std::optional<fs::path> DataFiles::file_path(std::string_view name) const {
    const auto it = paths_.find(to_upper_ascii(name));
    if (it == paths_.end()) {
        return std::nullopt;
    }
    return it->second;
}

namespace {

// What the original of the copy in this folder starts in: an import has noted it or its edition says it, an installed
// copy says it itself.
std::optional<DataLanguage> original_language(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_regular_file(dir / kManifestName, ec)) {
        return language_of_installed_copy(dir);
    }
    try {
        const Manifest manifest = read_manifest(dir);
        if (const auto own = data_language_of(manifest.original_language)) {
            return own;
        }
        const EditionTable& table = builtin_edition_table();
        const auto edition = std::ranges::find(table.profiles, manifest.edition_id, &EditionProfile::id);
        return edition != table.profiles.end() ? data_language_of(edition->language_hint) : std::nullopt;
    } catch (const ImportError& e) {
        OPENMOO2_LOG_DEBUG("content", "the language of the original stays unknown: {}", log::untrusted(e.what()));
        return std::nullopt;
    }
}

}  // namespace

HasFile DataFiles::has_file() const {
    return [this](std::string_view name) { return paths_.contains(name); };  // the names are upper case
}

const LanguageAnswer& DataFiles::language_answer() const {
    if (!language_) {
        const HasFile there = has_file();
        // Asked only when there is something to decide: the other answers read files.
        std::size_t count = 0;
        for (std::size_t n = 0; n < kDataLanguages; ++n) {
            count += has_language(there, static_cast<DataLanguage>(n)) ? std::size_t{1} : std::size_t{0};
        }
        const bool alone = count < 2;
        language_ = language_of_data(there, chosen_language_, alone ? std::nullopt : original_language(dir_),
                                     alone ? std::string{} : computer_language());
        constexpr std::array<std::string_view, 4> kReasons{"chosen", "as the original of this copy", "as the computer",
                                                           "the first one there"};
        OPENMOO2_LOG_INFO("content", "language of the game data: {} ({}), {} there",
                          data_language_word(language_->language).code,
                          kReasons[static_cast<std::size_t>(language_->reason)], count);
        if (chosen_language_ != DataLanguage::automatic && chosen_language_ != language_->language) {
            OPENMOO2_LOG_WARN("content", "the game data have no texts in '{}', the language that was chosen",
                              data_language_word(chosen_language_).code);
        }
    }
    return *language_;
}

DataLanguage DataFiles::language() const {
    return language_answer().language;
}

LanguageReason DataFiles::language_reason() const {
    return language_answer().reason;
}

void DataFiles::choose_language(DataLanguage chosen) {
    chosen_language_ = chosen;
    language_.reset();
}

std::vector<DataLanguage> DataFiles::languages() const {
    return languages_to_choose(has_file());
}

Expected<std::shared_ptr<const formats::LbxArchive>, std::string> DataFiles::archive(std::string_view name) {
    const std::string up = to_upper_ascii(name);
    if (auto it = open_.find(up); it != open_.end()) {
        return it->second;
    }
    const auto path = paths_.find(up);
    if (path == paths_.end()) {
        if (error_.empty()) {
            report_missing(dir_, up);
        }
        return Unexpected<std::string>{
            error_.empty() ? std::format("archive '{}' is not in the data folder '{}'", up, to_utf8(dir_)) : error_};
    }
    auto file = formats::read_lbx_file(path->second);
    if (!file && file.error().code == formats::LbxErrorCode::io && may_wait(up)) {
        OPENMOO2_LOG_INFO("content", "archive {} cannot be read, one more try: {}", log::untrusted(up),
                          log::untrusted(file.error().message));
        std::this_thread::sleep_for(kSecondTryAfter);
        file = formats::read_lbx_file(path->second);
    }
    if (!file) {
        OPENMOO2_LOG_WARN("content", "archive {} refused: {}", log::untrusted(up),
                          log::untrusted(file.error().message));
        return Unexpected<std::string>{file.error().message};
    }
    if (file->kind != formats::LbxFileKind::archive) {
        return Unexpected<std::string>{std::format("'{}' is a video, not an archive", to_utf8(path->second))};
    }
    auto shared = std::make_shared<const formats::LbxArchive>(std::move(file->archive));
    OPENMOO2_LOG_DEBUG("content", "opened {} ({} entries)", up, shared->count());
    open_.emplace(up, shared);
    return shared;
}

bool DataFiles::is_open(std::string_view name) const {
    return open_.contains(to_upper_ascii(name));
}

void DataFiles::let_go(std::string_view name) {
    open_.erase(to_upper_ascii(name));
}

// Whether a second try of this archive may wait; notes the time.
bool DataFiles::may_wait(const std::string& name) {
    const auto now = std::chrono::steady_clock::now();
    const auto [at, first] = waited_.try_emplace(name, now);
    if (!first && now - at->second < kNoWaitFor) {
        return false;
    }
    at->second = now;
    return true;
}

// Looks in the folder for an archive that was not there when it was opened.
bool DataFiles::look_again(std::string_view name) {
    const std::string up = to_upper_ascii(name);
    if (paths_.contains(up)) {
        return true;
    }
    std::error_code ec;
    for (fs::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (it->is_regular_file(ec2) && to_upper_ascii(to_utf8(it->path().filename())) == up) {
            OPENMOO2_LOG_INFO("content", "archive {} is in the data folder now", log::untrusted(up));
            paths_.emplace(up, it->path());
            return true;
        }
    }
    return false;
}

Expected<std::span<const std::uint8_t>, std::string> DataFiles::entry(std::string_view archive_name,
                                                                      std::size_t index) {
    auto a = archive(archive_name);
    if (!a) {
        return Unexpected<std::string>{a.error()};
    }
    if (index >= (*a)->count()) {
        OPENMOO2_LOG_DEBUG("content", "{}: entry {} of {} does not exist", log::untrusted(archive_name), index,
                           (*a)->count());
        return Unexpected<std::string>{std::format("{} has {} entries, entry {} was requested",
                                                   to_upper_ascii(archive_name), (*a)->count(), index)};
    }
    return std::span<const std::uint8_t>{(*a)->entries[index]};
}

}  // namespace openmoo2::content
