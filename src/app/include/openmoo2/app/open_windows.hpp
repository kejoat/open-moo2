// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What waits for the player after a turn, for a save made while one of its windows is open (#554, Remake only). A
// window that only tells something counts as read when it opens. When the game is saved before it is closed, the save
// holds the game as it was before the window, so that it opens again after loading, with the same words: the draws of
// the reading happen again from the same state of the generator.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/ui/news_screen.hpp"

namespace openmoo2::app {

struct Session;

// The windows of a turn that stand in no table of the game: the session's `pending_...` lists.
struct WaitingWindows {
    std::uint16_t empire = 0;  // whose they are
    std::optional<sim::InvaderNotice> invaders{};
    std::vector<ui::NewsStory> news{};
    std::vector<std::string> reports{};  // boxes of the program, in the codes of the game's fonts
    bool summary = false;
    std::optional<std::uint16_t> landing{};  // the planet of a colony just founded whose landing is not over (#1145)
    // Several humans at one computer: whom the turn cost the empire and who has not been told yet (#599), of any
    // empire.
    std::vector<std::uint16_t> fallen{};
    // Several humans at one computer: the empires that left the game in the turn whose news he has not heard (#1437).
    std::vector<sim::EmpireEnd> ended{};
    // The same for the colonies that went with their star in that turn: its news still name them (#2005).
    std::vector<sim::GoneColony> gone{};
    // What the program has to say to whoever sits down next (SeatMemory::notices), of any empire.
    std::vector<std::string> notices{};
    // One person is left and sat at another computer: the turn left its news to him, and he has not heard them. With
    // several people it always does.
    bool unheard = false;
    [[nodiscard]] bool empty() const noexcept {
        return !unheard && !invaders && news.empty() && reports.empty() && !summary && !landing && fallen.empty() &&
               ended.empty() && gone.empty() && notices.empty();
    }
};

// As lines of the Remake save's section `wind` (docs/design/remake-save.md), one block per empire; no lines when
// nothing waits.
[[nodiscard]] std::vector<std::string> format_waiting_windows(std::span<const WaitingWindows> windows);
// A line that is none is logged and left out, a block without anything too.
[[nodiscard]] std::vector<WaitingWindows> parse_waiting_windows(std::span<const std::string> lines);

// The game before a window that is open now, and what waited then.
struct OpenWindow {
    std::shared_ptr<const save::SaveFile> before{};
    std::shared_ptr<const save::SaveFile> after{};  // the game while it is open; another one = an order was given
    WaitingWindows waiting{};
    ReplayRecorder::Mark replay{};
    std::size_t journal = 0;  // lines of the journal
};
// The state to remember before the next window is chosen; `window_opened` keeps it when one opens.
[[nodiscard]] OpenWindow before_window(const Session& session);
void window_opened(Session& session, OpenWindow before);
// The window a save has to go back behind; null = none is open, an order was given since, or a Classic game.
[[nodiscard]] const OpenWindow* unread_window(const Session& session) noexcept;

// The game a save made now holds: the session's, or the one before the open window.
[[nodiscard]] std::shared_ptr<const save::SaveFile> game_to_save(const Session& session);
// Whether one of the session's `pending_...` lists has something to show, or somebody of a campaign waits to speak.
[[nodiscard]] bool waiting_windows(const Session& session) noexcept;
// The lines for that save.
[[nodiscard]] std::vector<std::string> waiting_window_lines(const Session& session);
// After loading, when the empire's human sits at the screen: what waited for him waits again.
void restore_waiting_windows(Session& session);

}  // namespace openmoo2::app
