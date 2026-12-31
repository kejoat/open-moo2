// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A file dropped on the Remake window (#2526). Checking and answering are separate so nothing is written on sight.
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

#include "openmoo2/app/campaign_game.hpp"

namespace openmoo2::ui {
class ScreenStack;
}

namespace openmoo2::app {

// What the player sees, in UTF-8. Only a checked file offers an answer. Its result is empty on success.
struct CampaignDrop {
    std::string text{};
    bool conflict = false;
    std::function<std::string(bool replace)> install{};
};

// The same checks and hint as in the list.
[[nodiscard]] std::string without_room(const Session& session, const campaign::Package& package);
[[nodiscard]] std::string campaign_zip_hint(const Session& session);
[[nodiscard]] std::string campaign_ending(const std::filesystem::path& file);
inline constexpr std::size_t kMostListed = 200;  // entries the list and the check for duplicates look at

// Empty for Classic and unrelated files. The answer belongs to this session.
[[nodiscard]] CampaignDrop review_campaign_drop(const Options& options, Session& session,
                                                const std::filesystem::path& file);
// `before` stands above what the box says, UTF-8. `in_list`: the list of campaigns lies below and shows the new one,
// else a line says that it was copied.
[[nodiscard]] ui::Transition drop_campaign(const Options& options, Session& session, const std::filesystem::path& file,
                                           std::string_view before = {}, bool in_list = false);

// What the player drops on the window. One file waits until its question may open; it then says that it had to wait,
// and that others dropped meanwhile were not taken.
class DroppedFiles {
public:
    void add(std::string file);  // its path as the window names it, UTF-8
    // The same on the import page of the first start, where nothing can be asked yet: it has to wait (#2829).
    void add_early(std::string file);
    // In every round of the main loop.
    void take_up(const Options& options, Session& session, ui::ScreenStack& stack);
    [[nodiscard]] bool waiting() const noexcept { return !file_.empty(); }

private:
    [[nodiscard]] static bool may_ask(const Session& session, ui::ScreenStack& stack);
    std::string file_{};
    bool waited_ = false;
    std::size_t others_ = 0;
};

}  // namespace openmoo2::app
