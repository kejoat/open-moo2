// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the windows before a campaign say about things its author has set (#994, docs/design/campaign-start.md; Remake
// only), and which values the page of the options offers there. Own words in English and German, UTF-8.
#include <array>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

inline constexpr Bilingual kSetByCampaign{"Set by the campaign", "Von der Kampagne festgelegt"};
inline constexpr Bilingual kSetByCampaignHelp{
    "The author of this campaign has set this, so it cannot be changed here.",
    "Das hat der Autor dieser Kampagne festgelegt, darum lässt es sich hier nicht ändern."};
inline constexpr Bilingual kRaceNotHere{"This campaign cannot be played with this race.",
                                        "Mit diesem Volk ist diese Kampagne nicht spielbar."};
inline constexpr Bilingual kPictureNotHere{"In this campaign your own race cannot have this picture.",
                                           "In dieser Kampagne kann dein eigenes Volk dieses Bild nicht haben."};
inline constexpr Bilingual kPickNotHere{"The campaign does not allow this pick.",
                                        "Diese Eigenschaft erlaubt die Kampagne nicht."};
inline constexpr Bilingual kYourChoice{"your choice", "deine Wahl"};

// The values the page of the options offers; one that is not named is set by the campaign.
struct OptionLimits {
    // By sim::OptionKind, in the order of the clicks. Empires by their number, 0 = a random one.
    std::array<std::vector<int>, sim::kOptionKinds> values{};
    std::array<bool, 3> switches{};              // battles by hand, events, invaders: whether they can be switched
    std::optional<std::pair<int, int>> drawn{};  // the number of empires is drawn between these two
    Language language = Language::english;
    sim::GalaxyOptions galaxy{};  // how many empires a size holds
};

}  // namespace openmoo2::ui
