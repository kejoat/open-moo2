// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The people of a network game in its save (saved_seats.hpp).
#include "openmoo2/app/saved_seats.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <format>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

#include "openmoo2/app/door.hpp"
#include "openmoo2/app/net_messages.hpp"
#include "openmoo2/app/seat_store.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"

namespace openmoo2::app {
namespace {

constexpr std::size_t kBytesOfLine = 1500;                // hex of them fits into a line of the save
constexpr std::size_t kMostNews = std::size_t{1} << 18U;  // bytes for one person; far above what a turn has

// The next word of a line; the blank behind it goes.
std::string_view take(std::string_view& line) {
    const std::size_t end = std::min(line.find(' '), line.size());
    const std::string_view word = line.substr(0, end);
    line.remove_prefix(std::min(end + 1, line.size()));
    return word;
}
template <class Number>
std::optional<Number> number(std::string_view word) {
    Number out{};
    const char* const last = word.data() + word.size();
    const auto [end, ec] = std::from_chars(word.data(), last, out);
    return ec == std::errc{} && end == last && !word.empty() ? std::optional{out} : std::nullopt;
}

// Adds the bytes of a hex text; false when it is none.
bool add_hex(std::vector<std::uint8_t>& out, std::string_view hex) {
    if (hex.empty() || hex.size() % 2 != 0 || out.size() + hex.size() / 2 > kMostNews) {
        return false;
    }
    for (std::size_t n = 0; n < hex.size(); n += 2) {
        std::uint8_t byte = 0;
        const char* const at = hex.data() + n;
        const auto [end, ec] = std::from_chars(at, at + 2, byte, 16);
        if (ec != std::errc{} || end != at + 2) {
            return false;
        }
        out.push_back(byte);
    }
    return true;
}

bool lives(const Session& session, std::uint16_t empire) {
    const auto seats = save::living_seats(*session.save);
    return std::ranges::find(seats, empire, &save::Seat::empire) != seats.end();
}

}  // namespace

std::vector<std::string> saved_seat_lines(const Session& session) {
    std::vector<std::string> lines;
    if (!session.game_is_remake() || !session.save) {
        return lines;
    }
    for (const std::uint16_t empire : session.seats_elsewhere) {
        if (lives(session, empire)) {
            lines.push_back(std::format("{} elsewhere", empire));
        }
    }
    // Also while nobody plays elsewhere: it says which game this is another state of.
    if (is_game_id(session.net_game_id)) {
        lines.insert(lines.begin(), "game " + session.net_game_id);
    }
    const std::uint32_t today = save::full_stardate(*session.save);
    for (const auto& [empire, news] : session.far_news) {
        if (!news || !lives(session, empire) || save::reports_done(*session.save, empire)) {
            continue;  // read
        }
        const auto bytes = write_news(*news);
        if (!bytes || bytes->size() > kMostNews) {
            OPENMOO2_LOG_WARN("app", "the news of empire {} are not saved: {}", empire,
                              bytes ? std::format("{} bytes", bytes->size()) : bytes.error());
            continue;
        }
        for (std::size_t from = 0; from < bytes->size(); from += kBytesOfLine) {
            std::string line = std::format("{} news {} {} ", empire, today, kNetForm);
            const std::size_t end = std::min(from + kBytesOfLine, bytes->size());
            for (std::size_t n = from; n < end; ++n) {
                std::format_to(std::back_inserter(line), "{:02x}", static_cast<unsigned>((*bytes)[n]));
            }
            lines.push_back(std::move(line));
        }
    }
    return lines;
}

void restore_saved_seats(Session& session, std::span<const std::string> lines) {
    session.seats_elsewhere.clear();
    session.far_news.clear();
    session.net_game_id.clear();
    if (!session.save) {
        return;
    }
    const std::uint32_t today = save::full_stardate(*session.save);
    std::map<std::uint16_t, std::vector<std::uint8_t>> bytes;
    std::set<std::uint16_t> broken;  // a line of these news does not count, so none does
    std::size_t odd = 0;             // told once: a file can have very many
    for (const std::string& whole : lines) {
        std::string_view line = whole;
        if (constexpr std::string_view kGame = "game "; line.starts_with(kGame)) {
            line.remove_prefix(kGame.size());
            const bool first = session.net_game_id.empty() && is_game_id(line);
            session.net_game_id = first ? std::string{line} : session.net_game_id;
            odd += first ? 0U : 1U;
            continue;
        }
        const auto empire = number<std::uint16_t>(take(line));
        const std::string_view what = take(line);
        if (!empire || !lives(session, *empire)) {
            ++odd;
        } else if (what == "elsewhere" && line.empty()) {
            session.seats_elsewhere.insert(*empire);
        } else if (what == "news") {
            const auto date = number<std::uint32_t>(take(line));
            const auto form = number<std::uint16_t>(take(line));
            if (date != today || form != kNetForm || !add_hex(bytes[*empire], line)) {
                broken.insert(*empire);
                ++odd;
            }
        } else {
            ++odd;
        }
    }
    for (const auto& [empire, news] : bytes) {
        if (broken.contains(empire)) {
            continue;
        }
        if (auto read = read_news(news)) {
            session.far_news[empire] = std::make_shared<const SeatNews>(std::move(*read));
        } else {
            ++odd;
        }
    }
    if (odd > 0) {
        OPENMOO2_LOG_WARN("app",
                          "people of the save: {} of {} lines do not count (no such person, another turn or form)", odd,
                          lines.size());
    }
    if (!session.seats_elsewhere.empty()) {
        OPENMOO2_LOG_INFO("app", "a network game: {} people sat at other computers, {} have news to read",
                          session.seats_elsewhere.size(), session.far_news.size());
    }
}

void tell_kept_news(Session& session, std::uint16_t empire) {
    const auto kept = session.far_news.find(empire);
    if (kept == session.far_news.end() || !session.save) {
        return;
    }
    const std::shared_ptr<const SeatNews> news = kept->second;
    session.far_news.erase(kept);
    if (!news) {
        return;
    }
    for (const std::string& report : news->reports) {
        if (is_lost_planet_box(report)) {
            session.pending_reports.push_back(lost_planet_words(session, report));
        }
    }
    if (!news->new_ships.leaving.empty()) {
        session.new_ships_unread = news->new_ships;  // they have left when he sat down first, unheard
    }
    if (!session.pending_news.empty() || session.pending_invaders) {
        return;  // the turn has brought its own
    }
    const auto state = save::to_turn_state(*session.save, session.save_name);
    if (!state) {
        OPENMOO2_LOG_WARN("app", "the news of empire {} are not told: {}", empire, state.error().message);
        return;
    }
    tell_turn_news(session, *state, news->news);
    OPENMOO2_LOG_INFO("app", "empire {}: {} news somebody at another computer had got are told here", empire,
                      session.pending_news.size());
}

}  // namespace openmoo2::app
