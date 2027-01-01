// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Windows after a turn in a save (open_windows.hpp): the state before an open one, the lines of section `wind`.
#include "openmoo2/app/open_windows.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>
#include <string_view>
#include <utility>

#include "mod_scripts.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/turn_reports.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::app {
namespace {

constexpr int kMostKind = 255, kMostLine = 255;
constexpr int kMostPlanet = 0xFFFE;          // the word behind it means "none"
constexpr std::size_t kMostNews = 100;       // far more than a turn has
constexpr std::size_t kMostGone = 100;       // one star explodes in a turn, with five colonies at most
constexpr std::size_t kLongestText = 1900;   // as written; two of them fit a line of the save (4,096 bytes)
constexpr std::string_view kEscaped = "%|";  // besides everything that is not printable ASCII

// Text in the codes of the game's fonts as printable ASCII.
std::string escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (out.size() + 3 > kLongestText) {
            break;
        }
        if (c < 0x20 || c > 0x7E || kEscaped.find(c) != std::string_view::npos) {
            out += std::format("%{:02X}", static_cast<unsigned char>(c));
        } else {
            out += c;
        }
    }
    return out;
}

std::optional<std::string> unescape(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            out += text[i];
            continue;
        }
        unsigned value = 0;
        const std::string_view hex = text.substr(i + 1, 2);
        const auto [end, error] = std::from_chars(hex.data(), hex.data() + hex.size(), value, 16);
        if (hex.size() != 2 || error != std::errc{} || end != hex.data() + hex.size()) {
            return std::nullopt;
        }
        out += static_cast<char>(static_cast<unsigned char>(value));
        i += 2;
    }
    return out;
}

// Takes the text up to the next `end` off `line`.
std::string_view take(std::string_view& line, char end) {
    const std::size_t at = line.find(end);
    const std::string_view word = line.substr(0, at);
    line = at == std::string_view::npos ? std::string_view{} : line.substr(at + 1);
    return word;
}

std::optional<int> number(std::string_view text, int most) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    const bool good = error == std::errc{} && end == text.data() + text.size() && value >= 0 && value <= most;
    return good ? std::optional{value} : std::nullopt;
}

// The empire whose block begins with this line; nullopt for another line.
std::optional<std::uint16_t> block_of(std::string_view line) {
    if (take(line, ' ') != "empire") {
        return std::nullopt;
    }
    const auto n = number(line, sim::kMostEmpires - 1);
    return n ? std::optional{static_cast<std::uint16_t>(*n)} : std::nullopt;
}

// One line into `out`; false when it is none.
bool parse_line(std::string_view line, WaitingWindows& out) {
    const std::string_view word = take(line, ' ');
    if (word == "invaders") {
        const auto room = number(take(line, ' '), 1);
        const auto text = number(line, kMostLine);
        if (room && text) {
            out.invaders = sim::InvaderNotice{.room = *room == 1, .line = *text};
        }
        return room && text;
    }
    if (word == "news") {
        const auto kind = number(take(line, ' '), kMostKind);
        auto intro = unescape(take(line, '|'));
        auto text = unescape(line);
        if (!kind || !intro || !text || out.news.size() >= kMostNews) {
            return false;
        }
        out.news.push_back({.kind = *kind, .intro = std::move(*intro), .text = std::move(*text)});
        return true;
    }
    if (word == "report" || word == "notice") {
        // As many as there are: a campaign can tell hundreds in one turn, and the section has its own largest size.
        auto text = unescape(line);
        if (!text) {
            return false;
        }
        (word == "report" ? out.reports : out.notices).push_back(std::move(*text));
        return true;
    }
    if (word == "landing") {
        const auto planet = number(line, kMostPlanet);
        if (planet) {
            out.landing = static_cast<std::uint16_t>(*planet);
        }
        return planet.has_value();
    }
    if (word == "fallen") {
        const auto n = number(line, sim::kMostEmpires - 1);
        if (n && out.fallen.size() < sim::kMostEmpires) {
            out.fallen.push_back(static_cast<std::uint16_t>(*n));
        }
        return n.has_value();
    }
    if (word == "ended") {
        const auto empire = number(take(line, ' '), sim::kMostEmpires - 1);
        const auto master = line == "-" ? std::optional{-1} : number(line, sim::kMostEmpires - 1);
        if (empire && master && out.ended.size() < sim::kMostEmpires) {
            out.ended.push_back({.empire = *empire, .master = *master});
        }
        return empire && master;
    }
    if (word == "unheard") {
        out.unheard = true;
        return true;
    }
    if (word == "gone") {
        const auto colony = number(take(line, ' '), kMostPlanet);
        const auto planet = number(line, kMostPlanet);
        if (colony && planet && out.gone.size() < kMostGone) {
            out.gone.push_back({.colony = *colony, .planet = *planet});
        }
        return colony && planet;
    }
    out.summary = out.summary || word == "summary";
    return word == "summary";
}

// What the session's lists hold now.
WaitingWindows waiting_now(const Session& session) {
    return {.empire = session.viewer,
            .invaders = session.pending_invaders,
            .news = session.pending_news,
            .reports = session.pending_reports,
            .summary = session.pending_summary,
            .landing = session.pending_landing};
}

// Whether the planet has a colony of the viewer: only then a landing of a loaded save can go on.
bool own_colony_on(const Session& session, std::uint16_t planet) {
    if (!session.save || planet >= session.save->planets.size()) {
        return false;
    }
    const std::uint16_t colony = session.save->planets[planet].colony;
    return colony < session.save->colonies.size() && session.save->colonies[colony].owner == session.viewer;
}

}  // namespace

namespace {

// The block of one empire.
void format_block(const WaitingWindows& w, std::vector<std::string>& lines) {
    if (w.empty()) {
        return;
    }
    lines.push_back(std::format("empire {}", w.empire));
    if (w.invaders) {
        lines.push_back(std::format("invaders {} {}", w.invaders->room ? 1 : 0, w.invaders->line));
    }
    for (const ui::NewsStory& story : w.news) {
        lines.push_back(std::format("news {} {}|{}", story.kind, escape(story.intro), escape(story.text)));
    }
    for (const std::string& report : w.reports) {
        lines.push_back(std::format("report {}", escape(report)));
    }
    if (w.summary) {
        lines.emplace_back("summary");
    }
    if (w.landing) {
        lines.push_back(std::format("landing {}", *w.landing));
    }
    if (w.unheard) {
        lines.emplace_back("unheard");
    }
    for (const std::uint16_t empire : w.fallen) {
        lines.push_back(std::format("fallen {}", empire));
    }
    for (const sim::EmpireEnd& end : w.ended) {
        lines.push_back(end.master < 0 ? std::format("ended {} -", end.empire)
                                       : std::format("ended {} {}", end.empire, end.master));
    }
    for (const sim::GoneColony& g : w.gone) {
        lines.push_back(std::format("gone {} {}", g.colony, g.planet));
    }
    for (const std::string& notice : w.notices) {
        lines.push_back(std::format("notice {}", escape(notice)));
    }
}

}  // namespace

std::vector<std::string> format_waiting_windows(std::span<const WaitingWindows> windows) {
    std::vector<std::string> lines;
    for (const WaitingWindows& w : windows) {
        format_block(w, lines);
    }
    return lines;
}

std::vector<WaitingWindows> parse_waiting_windows(std::span<const std::string> lines) {
    std::vector<WaitingWindows> out;
    std::size_t at = 0;   // the block the lines go to
    std::size_t odd = 0;  // told once, not line by line: a file can have very many (#1064)
    for (const std::string& line : lines) {
        const auto empire = block_of(line);
        if (empire || out.empty()) {
            // A second block of an empire goes on with its first one.
            const std::uint16_t whose = empire.value_or(std::uint16_t{0});
            const auto known = std::ranges::find(out, whose, &WaitingWindows::empire);
            at = static_cast<std::size_t>(known - out.begin());
            if (known == out.end()) {
                out.push_back({.empire = whose});
            }
        }
        if (!empire && !parse_line(line, out[at])) {
            ++odd;
        }
    }
    if (odd > 0) {
        OPENMOO2_LOG_WARN("app", "waiting windows of the save: {} of {} lines are not understood and left out", odd,
                          lines.size());
    }
    std::erase_if(out, [](const WaitingWindows& w) { return w.empty(); });
    return out;
}

OpenWindow before_window(const Session& session) {
    return {.before = session.save,
            .after = {},
            .waiting = waiting_now(session),
            .replay = session.replay.mark(),
            .journal = session.journal.size()};
}

void window_opened(Session& session, OpenWindow before) {
    before.after = session.save;
    session.open_window = std::move(before);
}

const OpenWindow* unread_window(const Session& session) noexcept {
    const bool there = session.game_is_remake() && session.open_window && session.open_window->before &&
                       session.open_window->after == session.save;
    return there ? &*session.open_window : nullptr;
}

std::shared_ptr<const save::SaveFile> game_to_save(const Session& session) {
    const OpenWindow* window = unread_window(session);
    return window != nullptr ? window->before : session.save;
}

bool waiting_windows(const Session& session) noexcept {
    return session.pending_invaders || !session.pending_news.empty() || !session.pending_reports.empty() ||
           session.pending_summary || scene_waits(session) || mod_asks(session);
}

std::vector<std::string> waiting_window_lines(const Session& session) {
    if (session.game_is_classic()) {
        return {};
    }
    // What the load brought for those who have not sat down since, then what waits for the one at the screen (#1008).
    std::vector<WaitingWindows> all = session.loaded_windows;
    const OpenWindow* window = unread_window(session);
    WaitingWindows now = window != nullptr ? window->waiting : waiting_now(session);
    auto own = std::ranges::find(all, now.empire, &WaitingWindows::empire);
    if (own == all.end()) {
        all.push_back(std::move(now));
        own = all.end() - 1;
    }
    if (session.seats) {
        const std::vector<std::uint16_t>& fallen = session.seats->fallen;
        own->fallen.insert(own->fallen.end(), fallen.begin(), fallen.end());
        const std::vector<std::string>& notices = session.seats->notices;
        own->notices.insert(own->notices.end(), notices.begin(), notices.end());
    }
    for (WaitingWindows& w : all) {
        w.unheard = false;  // of the turn before
    }
    if (news_wait(session) && !hotseat_game(session)) {
        own->unheard = true;
    }
    return format_waiting_windows(all);
}

void restore_waiting_windows(Session& session) {
    const auto own = std::ranges::find(session.loaded_windows, session.viewer, &WaitingWindows::empire);
    if (own == session.loaded_windows.end()) {
        return;
    }
    WaitingWindows w = std::move(*own);
    session.loaded_windows.erase(own);
    OPENMOO2_LOG_INFO("app", "windows that waited in the save: invaders {}, {} news, {} reports, summary {}",
                      w.invaders.has_value(), w.news.size(), w.reports.size(), w.summary);
    // Classic, one person left: those whose empire fell stay on the list until the Remake can tell them.
    if (!w.fallen.empty()) {
        if (!session.seats) {
            session.seats = std::make_shared<SeatMemory>();
        }
        session.seats->fallen.insert(session.seats->fallen.end(), w.fallen.begin(), w.fallen.end());
    }
    // A box that only waited for him to sit down (tell_mind_control) leaves the news he has just been given.
    if (w.invaders || !w.news.empty()) {
        session.pending_invaders = w.invaders;
        session.pending_news = std::move(w.news);
    }
    session.pending_reports.clear();
    for (const std::string& report : w.reports) {
        session.pending_reports.push_back(lost_planet_words(session, report));
    }
    // One person: what waited for whoever sits down next is his (several: open_next_player has taken it already).
    std::ranges::move(w.notices, std::back_inserter(session.pending_reports));
    session.pending_summary = session.pending_summary || w.summary;
    if (w.landing && own_colony_on(session, *w.landing)) {
        OPENMOO2_LOG_INFO("app", "the landing on planet {} was not over in the save", *w.landing);
        session.pending_landing = w.landing;
    } else if (w.landing) {
        OPENMOO2_LOG_WARN("app", "the save has a landing on planet {}, where player {} has no colony: left out",
                          *w.landing, session.viewer);
    }
}

}  // namespace openmoo2::app
