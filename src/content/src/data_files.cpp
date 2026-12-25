// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The archives of the data folder, opened on first use and kept.
#include "openmoo2/content/data_files.hpp"

#include <format>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>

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
