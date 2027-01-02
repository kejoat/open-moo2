// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A look at a save for a list, a question or Continue, never for a game that is played. One Continue looks at the same
// file several times, and another program may hold it between two of them: then what it has decided so far is worth
// nothing, and it looks at everything again after a moment (#2904, docs/design/held-files.md "Continue").
#include <chrono>
#include <filesystem>
#include <set>

#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2::app {

// What load_save_with_sidecar says, without its lines in the log.
[[nodiscard]] Expected<save::LoadedSave, save::SaveError> look_into_save(const std::filesystem::path& file);

// Which files another program held when this thread looked at them, as long as one lives; the inner one of two counts.
class HeldLooks {
public:
    HeldLooks() noexcept;
    ~HeldLooks();
    HeldLooks(const HeldLooks&) = delete;
    HeldLooks& operator=(const HeldLooks&) = delete;
    HeldLooks(HeldLooks&&) = delete;
    HeldLooks& operator=(HeldLooks&&) = delete;
    // Whoever looks at a file says here whether it was held.
    static void note(const std::filesystem::path& file, bool held);
    // The player is told of this file, so his next click waits for it again.
    static void told(const std::filesystem::path& file);
    [[nodiscard]] bool has(const std::filesystem::path& file) const { return files_.contains(file); }
    // Whether it helps to wait: not for a file that was held for a whole second and never free since.
    [[nodiscard]] bool worth_waiting() const;
    // The second is over: nobody waits for these files again until they were free once.
    void give_up() const;

private:
    std::set<std::filesystem::path> files_{};
    HeldLooks* outer_;
};

// Calls `look` until no file it looks at is held; then, or when the second of the click is over, its last answer
// counts. It can ask its argument what was held. `until`: one for all looks of a click, set by the first wait, so
// neither a slow folder nor a second look begins the second anew.
template <class Look>
auto look_patiently(ClickWait& until, const Look& look) {
    while (true) {
        const HeldLooks held;
        auto found = look(held);
        if (!held.worth_waiting()) {
            return found;
        }
        if (!until) {
            until = std::chrono::steady_clock::now() + kPatience;
        }
        if (!wait_for_next_try(*until)) {
            held.give_up();
            return found;
        }
    }
}

}  // namespace openmoo2::app
