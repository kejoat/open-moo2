// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Taking back the orders of the current turn (#302, docs/design/undo.md). A step keeps the game as it was before an
// order: the save itself (never changed in place, every order makes a new one), the journal's length and what waits
// outside the build queues. Taking it back puts exactly that back, the random generator with it. Whatever has told the
// player something, was answered or has happened ends the chain. Only in memory, never saved.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::app {

struct Session;

// Why the chain ended last.
enum class UndoEnd : std::uint8_t {
    nothing,   // it has not: no order was given
    turn,      // the turn ended or was handed in
    settled,   // a colony or outpost was founded, or the question about one answered
    answered,  // another empire was dealt with
    said,      // somebody of a campaign got an answer, who need not be of another empire (#2368)
    report,    // another empire's message after a turn was heard, or a report that drew something was read
    chance,    // something was drawn
    choice,    // an offer or a choice that is asked only once was answered
    changed,   // the game changed in another way
    rules,     // the rules of the game were changed (#1094)
    limit,     // the turn had more orders than are kept (kUndoSteps, #1919)
};

// What a step takes back, for the message.
enum class UndoWhat : std::uint8_t {
    build_list,
    purchase,
    colonists,
    research,
    fleet,
    relocation,
    tax,
    freighters,
    sale,
    design,
    leaders,
    spies,  // their task
    spies_sent,
    ignore,
    scrapping,
    conquered,
    ship_name,
    waiting,    // only the items that wait outside the build queues
    exploring,  // only which ships explore by themselves (#301)
    other,      // an order that is never taken back (it ends the chain)
    script,     // the orders that a mod has given with one press or at the start of a turn (#2847)
};

// `nothing` = the order can be taken back; otherwise the chain ends with it.
[[nodiscard]] UndoEnd undo_end_of(const sim::Command& command) noexcept;
[[nodiscard]] UndoWhat undo_what_of(const sim::Command& command) noexcept;
// An order that a screen gives by itself when it opens (the largest design of the build screen, #1818): nothing to take
// back, and it ends no chain. Who gives it calls absorb().
[[nodiscard]] bool given_by_screen(const sim::Command& command) noexcept;
[[nodiscard]] std::string_view undo_what_text(UndoWhat what, bool german) noexcept;
// The sentence for "nothing to take back".
[[nodiscard]] std::string_view undo_end_text(UndoEnd end, bool german) noexcept;

// A step holds a whole save: about 0.25 MB in the original's sizes, 1.3 MB at most (tests/app/undo_test.cpp). A large
// empire can give more orders than this in a turn; the message then says so.
inline constexpr std::size_t kUndoSteps = 200;

// How often what the program did by itself is made once more after an undo (UndoHistory::absorb).
enum class UndoOwn : std::uint8_t {
    each,            // everything of this kind is made once more
    largest_design,  // only the last one counts: it takes the place of the one before (#2137)
    mark,            // of the same mark of a screen (`number`) only the last one counts (#2268)
    empty_list,      // of filling the empty build list of the same colony (`number`) the first one, at its place
};
struct UndoSame {
    UndoOwn own = UndoOwn::each;
    std::uint64_t number = 0;
    friend bool operator==(const UndoSame&, const UndoSame&) = default;
};

// The orders of this turn that can be taken back (#302).
class UndoHistory {
public:
    // Another game: nothing is left of the last one.
    void reset() noexcept;
    // An order was applied; `drew` = the generator moved with it.
    void ordered(const sim::Command& command, bool drew) noexcept;
    // Nothing before this moment can be taken back.
    void end_chain(UndoEnd why) noexcept;
    // The step that the next observe() makes is called this, whatever orders are in it.
    void name_step(UndoWhat what) noexcept;
    // Whether the last step goes back to exactly this moment.
    struct Point;
    [[nodiscard]] bool last_goes_to(const Point& point) const noexcept;
    // Called after every input event and tick: what changed since the last call is one step.
    void observe(const Session& session);
    // A change the program made by itself (a mark of the screens, an order it gives for the player on leaving a
    // screen): it joins the step before. Call observe() before the change and this after it. `again` makes the change
    // once more after that step was taken back, where it still applies: only the player's order goes back.
    using Again = std::function<void(Session&)>;
    using Own = UndoOwn;
    using Same = UndoSame;
    void absorb(const Session& session, Again again = {}, Same same = {});
    // Puts back the game as before the last step; nullopt = there is none.
    std::optional<UndoWhat> take_back(Session& session);

    [[nodiscard]] std::size_t size() const noexcept { return steps_.size(); }
    [[nodiscard]] UndoEnd end() const noexcept { return end_; }
    // A choice of research was taken back in this turn: TURN asks for it once more when the game has none now (#1229).
    [[nodiscard]] bool research_back() const noexcept { return research_back_; }
    // The same for the answer about conquered people: without a new one the turn makes them citizens for good (#2255).
    [[nodiscard]] bool conquered_back() const noexcept { return conquered_back_; }
    // Those questions have their answers again.
    void answered_again() noexcept { research_back_ = conquered_back_ = false; }

    // The game at one moment, to go back to: before a step, or after a request of a person at another computer.
    struct Point {
        std::shared_ptr<const save::SaveFile> save{};
        std::size_t journal = 0;
        std::vector<BuildWait> waits{};
        std::vector<Scout> scouts{};  // the exploring ships (#301): E and STOP change them without an order
        std::optional<std::uint16_t> destination{};
        std::uint16_t viewer = 0;
        ReplayRecorder::Mark replay{};
        std::optional<sim::JobMemory> jobs{};  // Session::remembered_jobs, when they are of `save` (#718)
        std::uint32_t request = 0;             // Session::door: the last request answered then (#1722)
    };
    [[nodiscard]] static Point point_of(const Session& session);
    static void go_to(Session& session, const Point& point);

private:
    struct Step {
        Point before{};
        UndoWhat what = UndoWhat::waiting;
        struct After {
            Same same{};
            Again again{};
        };
        std::vector<After> after{};  // what the program did by itself since
        void add(After next);
    };
    std::vector<Step> steps_{};
    std::optional<Point> base_{};      // the game as last seen
    std::optional<UndoWhat> noted_{};  // the first order since then, or a purchase among them
    bool ended_ = false;               // end_chain() since then
    UndoEnd end_ = UndoEnd::nothing;
    bool research_back_ = false;
    bool conquered_back_ = false;
    void switched_off() noexcept;
};

}  // namespace openmoo2::app
