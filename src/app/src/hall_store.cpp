// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading and writing the hall of fame (hall_store.hpp).
#include "openmoo2/app/hall_store.hpp"

#include <system_error>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"

namespace openmoo2::app {

LoadedHall load_hall(const std::filesystem::path& file, const std::optional<sim::HallOfFame>& when_missing) {
    LoadedHall out;
    if (file.empty()) {
        return out;
    }
    auto bytes = read_file_bytes(file, kSmallFile, kPatience);
    if (!bytes) {
        out.unread = bytes.error().why == ReadError::Why::unreadable;
        OPENMOO2_LOG_DEBUG("app", "no hall of fame: {}: {}", log::path_str(file), bytes.error().text());
        if (!out.unread && when_missing) {
            out.hall = *when_missing;
        }
        return out;
    }
    auto parsed = sim::HallOfFame::parse(*bytes);
    if (!parsed) {
        OPENMOO2_LOG_WARN("app", "'{}' is ignored: {}", log::path_str(file), parsed.error());
        return out;
    }
    out.hall = std::move(*parsed);
    out.known = std::move(*bytes);
    return out;
}

bool save_hall(const std::filesystem::path& file, LoadedHall loaded, std::span<const HallScore> scores) {
    if (file.empty()) {
        return true;
    }
    if (loaded.unread) {  // the screens had to do without it: once more
        loaded = load_hall(file);
        if (loaded.unread) {
            OPENMOO2_LOG_WARN("app", "hall of fame: '{}' cannot be read, the scores are not entered",
                              log::path_str(file));
            return false;
        }
        for (const HallScore& score : scores) {
            (void)loaded.hall.insert(score.entry, score.cheated);
        }
    }
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    OPENMOO2_LOG_DEBUG("app", "writing the hall of fame to {}", log::path_str(file));
    const std::vector<std::uint8_t> bytes = loaded.hall.serialize();
    if (const auto problem = replace_known_file(file, loaded.known, bytes, kPatience)) {
        OPENMOO2_LOG_WARN("app", "hall of fame: '{}': {}", log::path_str(file),
                          file_problem_text(*problem, bytes.size()));
        return false;
    }
    return true;
}

}  // namespace openmoo2::app
