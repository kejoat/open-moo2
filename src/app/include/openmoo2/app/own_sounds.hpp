// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which files take the place of the game's music and sounds (#1883, docs/design/own-sounds.md): those of the
// switched-on mods in their order, then the player's own in the folders `music` and `sounds` beside that of the saves.
// Remake only, behind the setting `own_sounds`; Classic looks into no folder.
#include <filesystem>
#include <memory>
#include <optional>

#include "openmoo2/app/options.hpp"
#include "openmoo2/audio/own_sound.hpp"
#include "openmoo2/formats/own_sound.hpp"

namespace openmoo2::app {

struct Session;

// `music` or `sounds` beside the folder of the saves; empty without one.
[[nodiscard]] std::filesystem::path own_sounds_folder(const std::filesystem::path& save_dir, bool music);

// Looks into the folders and at the mods now, only at the heads of the files; null = there is nothing, or it is not
// wanted. What cannot be used stands in the small log, once a run, and the game's own sound counts.
[[nodiscard]] std::shared_ptr<const audio::OwnSounds> find_own_sounds(const Options& options, const Session& session);

// A file that cannot be used, for the player: the first one of a run, once.
struct RefusedSound {
    std::filesystem::path file{};
    formats::SoundFault fault = formats::SoundFault::not_a_wav;
};
[[nodiscard]] std::optional<RefusedSound> take_refused_sound();

}  // namespace openmoo2::app
