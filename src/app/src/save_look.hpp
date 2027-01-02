// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A look at a save for a list, a question or Continue, never for a game that is played. One Continue looks at the same
// file several times, and another program may hold it between two of them: then what it has decided so far is worth
// nothing, and it looks at everything again after a moment (#2904, docs/design/held-files.md "Continue").
#include <filesystem>
#include <set>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/read_file.hpp"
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
    // Whoever looks at a file without patience and finds it held says so here.
    static void note(const std::filesystem::path& file);
    [[nodiscard]] bool any() const noexcept { return !files_.empty(); }
    [[nodiscard]] bool has(const std::filesystem::path& file) const { return files_.contains(file); }

private:
    std::set<std::filesystem::path> files_{};
    HeldLooks* outer_;
};

// Calls `look` until no file it looks at is held, for a second at most; then its last answer counts, and it can ask
// its argument what was held. `waited`: this click has had its second, so nobody waits again.
template <class Look>
auto look_patiently(bool& waited, const Look& look) {
    for (Patience patience;;) {
        const HeldLooks held;
        auto found = look(held);
        if (!held.any() || waited) {
            return found;
        }
        if (!patience.wait()) {
            waited = true;
            return found;
        }
    }
}

}  // namespace openmoo2::app
