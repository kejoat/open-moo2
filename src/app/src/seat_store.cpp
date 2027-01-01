// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The file with the secrets of the seats (seat_store.hpp). A line each, the game used last at the end:
//   openmoo2-network-seats 3
//   host <game> <empire> <secret> <check>
//   guest <place> <secret> <whose computer, or -> <stardate x 10, 0 = not begun> <check>
// A secret: its name, which goes over the line openly (8 bytes), and the 32 bytes that never do. The seats in a file of
// versions 1 and 2 do not count.
// The check is the beginning of the SHA-256 of what stands before it. No text of the file ever goes into the log.
#include "openmoo2/app/seat_store.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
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
#include "openmoo2/net/wire.hpp"

namespace openmoo2::app {
namespace {

// Versions 1 and 2 held secrets that went over the line. No released program has written them.
constexpr std::string_view kHead = "openmoo2-network-seats 3",
                           kOldHeads[] = {"openmoo2-network-seats 1", "openmoo2-network-seats 2"},
                           kAnyHead = "openmoo2-network-seats ", kNobody = "-";
constexpr std::size_t kMostBytes = std::size_t{64} << 10U, kMostPlace = 260, kCheckDigits = 16;
constexpr std::size_t kMostWord = 3 * kMostPlace;  // a place as word_of() writes it
constexpr std::string_view kDigits = "0123456789abcdef";

struct Entry {
    bool host = false;
    std::string key{};  // the number of the game, or the place
    sim::PlayerId empire = 0;
    SeatKey secret{};
    std::string name = std::string{kNobody};  // as word_of() writes it
    std::uint32_t date = 0;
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

// And back.
std::string text_of(std::string_view word) {
    std::string out;
    for (std::size_t n = 0; n < word.size(); ++n) {
        unsigned code = 0;
        if (word[n] == '%' && n + 2 < word.size() &&
            std::from_chars(word.data() + n + 1, word.data() + n + 3, code, 16).ptr == word.data() + n + 3) {
            out += static_cast<char>(static_cast<unsigned char>(code));
            n += 2;
        } else {
            out += word[n];
        }
    }
    return out;
}

// A whole number as a word, nothing else.
template <class Number>
bool number_of(std::string_view word, Number& out) {
    const char* const last = word.data() + word.size();
    const auto [end, ec] = std::from_chars(word.data(), last, out);
    return ec == std::errc{} && end == last;
}

std::string hex_of(std::span<const std::uint8_t> bytes) {
    std::string out;
    for (const std::uint8_t byte : bytes) {
        out += kDigits[byte >> 4U];
        out += kDigits[byte & 15U];
    }
    return out;
}
// Its name, which goes over the line openly, and the secret itself.
std::string words_of(const SeatKey& key) {
    return hex_of(key.name) + hex_of(key.data());
}
// Nothing for another size, a sign that is none, and what can be no secret, such as all zeros after a power failure.
std::optional<SeatKey> secret_of(std::string_view hex) {
    SeatKey out;
    out.size = out.secret.value.size();
    if (hex.size() != 2 * (out.name.size() + out.size) || !all_digits(hex)) {
        return std::nullopt;
    }
    for (std::size_t n = 0; n < out.name.size() + out.size; ++n) {
        const char* const at = hex.data() + 2 * n;
        std::uint8_t& byte = n < out.name.size() ? out.name[n] : out.secret.value[n - out.name.size()];
        (void)std::from_chars(at, at + 2, byte, 16);
    }
    return out.seat_secret() ? std::optional{out} : std::nullopt;
}

std::string check_of(std::string_view line) {
    return sha256_hex(line).substr(0, kCheckDigits);
}

std::string line_of(const Entry& e) {
    const std::string line = e.host ? std::format("host {} {} {}", e.key, e.empire, words_of(e.secret))
                                    : std::format("guest {} {} {} {}", e.key, words_of(e.secret), e.name, e.date);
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
    if (words.size() != (out.host ? 4U : 5U) || (!out.host && words[0] != "guest")) {
        return std::nullopt;
    }
    const auto secret = secret_of(words[out.host ? 3 : 2]);
    if (!secret || (out.host ? !is_game_id(words[1]) : !is_place(words[1]))) {
        return std::nullopt;
    }
    if (!out.host) {
        if (!is_place(words[3]) || !number_of(words[4], out.date)) {
            return std::nullopt;
        }
        out.name = std::string{words[3]};
    }
    out.key = std::string{words[1]};
    out.secret = *secret;
    if (out.host && !number_of(words[2], out.empire)) {
        return std::nullopt;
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
    bool head = false, old = false;
    for (std::string_view rest = text; !rest.empty();) {
        const std::size_t end = std::min(rest.find('\n'), rest.size());
        std::string_view line = rest.substr(0, end);
        rest.remove_prefix(std::min(end + 1, rest.size()));
        line = line.ends_with('\r') ? line.substr(0, line.size() - 1) : line;
        if (!head) {
            head = true;
            old = std::ranges::find(kOldHeads, line) != std::end(kOldHeads);
            out.foreign = line != kHead && !old && line.starts_with(kAnyHead);
            damaged += line == kHead || old ? 0U : 1U;
        } else if (old) {
            damaged += line.empty() ? 0U : 1U;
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

// Takes the entries out that the new ones replace (`goes`), puts those at the end, and lets the games go that are too
// many.
bool write(const std::filesystem::path& file, const std::function<bool(const Entry&)>& goes, std::vector<Entry> now) {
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
    if (now.empty() && std::ranges::none_of(there.entries, goes)) {
        // No file is made to say that there is nothing. Where the folder is gone it may come back with the seats.
        std::error_code ec;
        return std::filesystem::is_directory(file.parent_path(), ec);
    }
    for (Entry& e : now) {  // what nobody has said anew stays as it was known
        const auto before = std::ranges::find_if(
            there.entries, [&e](const Entry& b) { return !b.host && b.key == e.key && b.secret == e.secret; });
        if (!e.host && before != there.entries.end()) {
            e.name = e.name == kNobody ? before->name : e.name;
            e.date = e.date == 0 ? before->date : e.date;
        }
    }
    std::erase_if(there.entries, goes);
    there.entries.insert(there.entries.end(), now.begin(), now.end());
    std::set<std::pair<bool, std::string>> games;
    std::map<std::string, std::size_t> at_place;
    std::vector<Entry> kept;
    for (auto e = there.entries.rbegin(); e != there.entries.rend(); ++e) {  // from the newest
        // Two seats of a guest at one address belong to two games.
        const std::pair game{e->host, e->host ? e->key : e->key + " " + hex_of(e->secret.name)};
        if (!e->host && ++at_place[e->key] > SeatStore::kMostAtPlace) {
            continue;
        }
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
    return text.size() == 2 * std::tuple_size_v<Luck> && all_digits(text);
}
std::string game_id_from(const Luck& luck) {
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
            if (secret.name == e.secret.name || secret == e.secret || empire == e.empire) {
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
    return write(file_, [&game](const Entry& e) { return e.host && e.key == game; }, std::move(now));
}

std::vector<SeatStore::Guest> SeatStore::guest_seats() const {
    std::vector<Guest> out;
    for (const Entry& e : content_of(file_).entries) {
        if (!e.host) {
            const std::string name = e.name == kNobody ? std::string{} : text_of(e.name);
            out.insert(out.begin(), {.place = text_of(e.key),
                                     .secret = e.secret,
                                     .host = net::signs_allowed(name, net::Signs::printed) ? name : std::string{},
                                     .stardate = e.date});
        }
    }
    return out;
}

std::optional<SeatKey> SeatStore::seat_at(const std::string& place) const {
    std::optional<SeatKey> out;
    const std::string word = word_of(place);
    for (const Entry& e : content_of(file_).entries) {
        out = !e.host && e.key == word ? std::optional{e.secret} : out;
    }
    return out;
}

bool SeatStore::keep_seat_at(const Guest& seat) {
    const std::string word = word_of(seat.place);
    if (word.empty() || !seat.secret.seat_secret()) {
        return false;
    }
    const std::string name = seat.host == kNobody ? "%2d" : word_of(seat.host);
    const auto goes = [&](const Entry& e) {
        return !e.host && e.key == word && (e.secret == seat.secret || e.date == 0);
    };
    return write(file_, goes,
                 {{.host = false,
                   .key = word,
                   .secret = seat.secret,
                   .name = name.empty() ? std::string{kNobody} : name,
                   .date = seat.stardate}});
}

}  // namespace openmoo2::app
