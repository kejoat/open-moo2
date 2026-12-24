// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Windows after a turn in a save (open_windows.hpp): the state before an open one, the lines of section `wind`.
#include "openmoo2/app/open_windows.hpp"

#include <charconv>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::app {
namespace {

constexpr int kMostKind = 255, kMostLine = 255;
constexpr std::size_t kMostEntries = 100;    // far more than a turn has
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

// One line into `out`; false when it is none.
bool parse_line(std::string_view line, WaitingWindows& out) {
    const std::string_view word = take(line, ' ');
    if (word == "empire") {
        const auto n = number(line, sim::kMostEmpires - 1);
        out.empire = static_cast<std::uint16_t>(n.value_or(0));
        return n.has_value();
    }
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
        if (!kind || !intro || !text || out.news.size() >= kMostEntries) {
            return false;
        }
        out.news.push_back({.kind = *kind, .intro = std::move(*intro), .text = std::move(*text)});
        return true;
    }
    if (word == "report") {
        auto text = unescape(line);
        if (!text || out.reports.size() >= kMostEntries) {
            return false;
        }
        out.reports.push_back(std::move(*text));
        return true;
    }
    if (word == "fallen") {
        const auto n = number(line, sim::kMostEmpires - 1);
        if (n && out.fallen.size() < sim::kMostEmpires) {
            out.fallen.push_back(static_cast<std::uint16_t>(*n));
        }
        return n.has_value();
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
            .summary = session.pending_summary};
}

}  // namespace

std::vector<std::string> format_waiting_windows(const WaitingWindows& w) {
    std::vector<std::string> lines;
    if (w.empty()) {
        return lines;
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
    for (const std::uint16_t empire : w.fallen) {
        lines.push_back(std::format("fallen {}", empire));
    }
    return lines;
}

WaitingWindows parse_waiting_windows(std::span<const std::string> lines) {
    WaitingWindows out;
    for (const std::string& line : lines) {
        if (!parse_line(line, out)) {
            OPENMOO2_LOG_WARN("app", "a waiting window of the save is not understood and left out ({} characters)",
                              line.size());
        }
    }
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
    const bool there = session.game_mode == save::SidecarMode::modern && session.open_window &&
                       session.open_window->before && session.open_window->after == session.save;
    return there ? &*session.open_window : nullptr;
}

std::shared_ptr<const save::SaveFile> game_to_save(const Session& session) {
    const OpenWindow* window = unread_window(session);
    return window != nullptr ? window->before : session.save;
}

bool waiting_windows(const Session& session) noexcept {
    return session.pending_invaders || !session.pending_news.empty() || !session.pending_reports.empty() ||
           session.pending_summary;
}

std::vector<std::string> waiting_window_lines(const Session& session) {
    if (session.game_mode != save::SidecarMode::modern) {
        return {};
    }
    const OpenWindow* window = unread_window(session);
    WaitingWindows waiting = session.loaded_windows ? *session.loaded_windows  // not sat down since the load
                             : window != nullptr    ? window->waiting
                                                    : waiting_now(session);
    if (session.seats) {
        const std::vector<std::uint16_t>& fallen = session.seats->fallen;
        waiting.fallen.insert(waiting.fallen.end(), fallen.begin(), fallen.end());
    }
    return format_waiting_windows(waiting);
}

void restore_waiting_windows(Session& session) {
    if (!session.loaded_windows || session.loaded_windows->empire != session.viewer) {
        return;
    }
    WaitingWindows w = std::move(*session.loaded_windows);
    session.loaded_windows.reset();
    OPENMOO2_LOG_INFO("app", "windows that waited in the save: invaders {}, {} news, {} reports, summary {}",
                      w.invaders.has_value(), w.news.size(), w.reports.size(), w.summary);
    session.pending_invaders = w.invaders;
    session.pending_news = std::move(w.news);
    session.pending_reports = std::move(w.reports);
    session.pending_summary = session.pending_summary || w.summary;
}

}  // namespace openmoo2::app
