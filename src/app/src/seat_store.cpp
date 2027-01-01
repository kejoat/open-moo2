// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The file with the secrets of the seats (seat_store.hpp). A line each, the game used last at the end:
//   openmoo2-network-seats 1
//   host <game> <empire> <secret> <check>
//   guest <place> <secret> <check>
// The check is the beginning of the SHA-256 of what stands before it. No text of the file ever goes into the log.
#include "openmoo2/app/seat_store.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <set>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/private_file.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2::app {
namespace {

constexpr std::string_view kHead = "openmoo2-network-seats 1", kAnyHead = "openmoo2-network-seats ";
constexpr std::size_t kMostBytes = std::size_t{64} << 10U, kMostPlace = 260, kCheckDigits = 16;
constexpr std::size_t kMostWord = 3 * kMostPlace;  // a place as word_of() writes it
constexpr std::string_view kDigits = "0123456789abcdef";

struct Entry {
    bool host = false;
    std::string key{};  // the number of the game, or the place
    sim::PlayerId empire = 0;
    SeatSecret secret{};
};

bool all_digits(std::string_view text) noexcept {
    return std::ranges::all_of(text, [](char c) { return kDigits.find(c) != std::string_view::npos; });
}
// What can stand in a line as one word.
bool is_place(std::string_view place) noexcept {
    return !place.empty() && place.size() <= kMostWord &&
           std::ranges::all_of(place, [](char c) { return c > 0x20 && c < 0x7F; });
}

// The place as one word of a line, whatever somebody has typed: a blank, the sign % and all that is no plain letter
// become % and two digits. "" = nothing that can be kept.
std::string word_of(const std::string& place) {
    std::string out;
    for (const char c : place.size() <= kMostPlace ? std::string_view{place} : std::string_view{}) {
        if (c > 0x20 && c < 0x7F && c != '%') {
            out += c;
        } else {
            out += std::format("%{:02x}", static_cast<unsigned>(static_cast<unsigned char>(c)));
        }
    }
    return out;
}

std::string hex_of(const SeatSecret& secret) {
    std::string out;
    for (const std::uint8_t byte : secret) {
        out += kDigits[byte >> 4U];
        out += kDigits[byte & 15U];
    }
    return out;
}
// Nothing for another size, a sign that is none, and all zeros, as a power failure can leave them.
std::optional<SeatSecret> secret_of(std::string_view hex) {
    SeatSecret out{};
    if (hex.size() != 2 * out.size() || !all_digits(hex)) {
        return std::nullopt;
    }
    for (std::size_t n = 0; n < out.size(); ++n) {
        const char* const at = hex.data() + 2 * n;
        (void)std::from_chars(at, at + 2, out[n], 16);
    }
    return out == SeatSecret{} ? std::nullopt : std::optional{out};
}

std::string check_of(std::string_view line) {
    return sha256_hex(line).substr(0, kCheckDigits);
}

std::string line_of(const Entry& e) {
    const std::string line = e.host ? std::format("host {} {} {}", e.key, e.empire, hex_of(e.secret))
                                    : std::format("guest {} {}", e.key, hex_of(e.secret));
    return line + " " + check_of(line);
}

std::optional<Entry> entry_of(std::string_view line) {
    const std::size_t last = line.rfind(' ');
    if (last == std::string_view::npos || check_of(line.substr(0, last)) != line.substr(last + 1)) {
        return std::nullopt;
    }
    std::vector<std::string_view> words;
    for (std::string_view rest = line.substr(0, last); !rest.empty();) {
        const std::size_t end = std::min(rest.find(' '), rest.size());
        words.push_back(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    Entry out{.host = !words.empty() && words[0] == "host"};
    if (words.size() != (out.host ? 4U : 3U) || (!out.host && words[0] != "guest")) {
        return std::nullopt;
    }
    const auto secret = secret_of(words.back());
    if (!secret || (out.host ? !is_game_id(words[1]) : !is_place(words[1]))) {
        return std::nullopt;
    }
    out.key = std::string{words[1]};
    out.secret = *secret;
    if (out.host) {
        const char* const end_of_word = words[2].data() + words[2].size();
        const auto [end, ec] = std::from_chars(words[2].data(), end_of_word, out.empire);
        if (ec != std::errc{} || end != end_of_word) {
            return std::nullopt;
        }
    }
    return out;
}

struct Content {
    std::vector<Entry> entries{};
    bool foreign = false;  // it is there and cannot be read, or a newer program wrote it: nothing is written over it
};

Content content_of(const std::filesystem::path& file) {
    Content out;
    const auto read = read_file_text(file, kMostBytes, std::chrono::milliseconds{300});
    if (!read && read.error().why == ReadError::Why::missing) {
        return out;
    }
    if (read && !only_ours(file)) {
        // The next time that seats are kept it is made anew, for this account alone.
        OPENMOO2_LOG_WARN("app", "'{}' is open to others: its seats do not count", log::path_str(file));
        return out;
    }
    const std::string text = read ? *read : std::string{};
    std::size_t damaged = 0;
    bool head = false;
    for (std::string_view rest = text; !rest.empty();) {
        const std::size_t end = std::min(rest.find('\n'), rest.size());
        std::string_view line = rest.substr(0, end);
        rest.remove_prefix(std::min(end + 1, rest.size()));
        line = line.ends_with('\r') ? line.substr(0, line.size() - 1) : line;
        if (!head) {
            head = true;
            out.foreign = line != kHead && line.starts_with(kAnyHead);
            damaged += line == kHead ? 0U : 1U;
        } else if (auto entry = entry_of(line)) {
            out.entries.push_back(std::move(*entry));
        } else {
            damaged += line.empty() ? 0U : 1U;
        }
    }
    out.foreign = out.foreign || !read;
    if (out.foreign) {
        OPENMOO2_LOG_WARN("app", "'{}' cannot be read by this program: no seat is kept", log::path_str(file));
        out.entries.clear();
    } else if (damaged > 0) {
        OPENMOO2_LOG_WARN("app", "'{}': {} damaged lines do not count, those seats need a new code",
                          log::path_str(file), damaged);
    }
    return out;
}

// Takes the entries of `key` out, puts the new ones at the end, and lets the games go that are too many.
bool write(const std::filesystem::path& file, bool host, const std::string& key, const std::vector<Entry>& now) {
    const FolderLock alone(file.parent_path(), std::chrono::milliseconds{500});
    if (alone.busy()) {  // another run of the program reads and writes there: its seats would be lost
        OPENMOO2_LOG_WARN("app", "'{}': another program is busy there, the seats are not kept now",
                          log::path_str(file));
        return false;
    }
    Content there = content_of(file);
    if (there.foreign) {
        return false;
    }
    const auto same = [&](const Entry& e) { return e.host == host && e.key == key; };
    if (now.empty() && std::ranges::none_of(there.entries, same)) {
        // No file is made to say that there is nothing. Where the folder is gone it may come back with the seats.
        std::error_code ec;
        return std::filesystem::is_directory(file.parent_path(), ec);
    }
    std::erase_if(there.entries, same);
    there.entries.insert(there.entries.end(), now.begin(), now.end());
    std::set<std::pair<bool, std::string>> games;
    std::vector<Entry> kept;
    for (auto e = there.entries.rbegin(); e != there.entries.rend(); ++e) {  // from the newest
        const std::pair game{e->host, e->key};
        const auto many = std::ranges::count_if(games, [&e](const auto& known) { return known.first == e->host; });
        if (games.contains(game) || static_cast<std::size_t>(many) < SeatStore::kMostGames) {
            games.insert(game);
            kept.push_back(*e);
        }
    }
    std::string text = std::string{kHead} + "\n";
    for (auto e = kept.rbegin(); e != kept.rend(); ++e) {
        text += line_of(*e) + "\n";
    }
    if (const auto problem = replace_private_file(file, bytes_of(text))) {
        OPENMOO2_LOG_WARN("app", "'{}': the seats are not kept for the next start: {}", log::path_str(file),
                          file_problem_text(*problem, text.size()));
        return false;
    }
    OPENMOO2_LOG_DEBUG("app", "'{}': {} seats kept", log::path_str(file), kept.size());
    return true;
}

}  // namespace

bool is_game_id(std::string_view text) noexcept {
    return text.size() == 2 * std::tuple_size_v<SeatSecret> && all_digits(text);
}
std::string game_id_from(const SeatSecret& luck) {
    return hex_of(luck);
}

SeatStore::Seats SeatStore::seats_of(const std::string& game) const {
    Seats out;
    std::set<sim::PlayerId> twice;
    for (const Entry& e : content_of(file_).entries) {
        if (!e.host || e.key != game) {
            continue;
        }
        for (const auto& [empire, secret] : out) {
            if (secret == e.secret || empire == e.empire) {
                twice.insert({empire, e.empire});
            }
        }
        out.emplace(e.empire, e.secret);
    }
    std::erase_if(out, [&twice](const auto& seat) { return twice.contains(seat.first); });
    return out;
}

bool SeatStore::keep_seats(const std::string& game, const Seats& seats) {
    if (!is_game_id(game)) {
        return false;
    }
    std::vector<Entry> now;
    for (const auto& [empire, secret] : seats) {
        now.push_back({.host = true, .key = game, .empire = empire, .secret = secret});
    }
    return write(file_, true, game, now);
}

std::optional<SeatSecret> SeatStore::seat_at(const std::string& place) const {
    std::optional<SeatSecret> out;
    const std::string word = word_of(place);
    for (const Entry& e : content_of(file_).entries) {
        out = !e.host && e.key == word ? std::optional{e.secret} : out;
    }
    return out;
}

bool SeatStore::keep_seat_at(const std::string& place, const SeatSecret& secret) {
    const std::string word = word_of(place);
    if (word.empty() || secret == SeatSecret{}) {
        return false;
    }
    return write(file_, false, word, {{.host = false, .key = word, .secret = secret}});
}

}  // namespace openmoo2::app
