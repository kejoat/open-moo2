// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which files take the place of the game's music and sounds (#1883, docs/design/own-sounds.md): those of the
// switched-on mods in their order, then the player's own in the folder `own-sounds` beside that of the saves.
// Remake only, behind the setting `own_sounds`; Classic looks into no folder.
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>

#include "openmoo2/app/options.hpp"
#include "openmoo2/audio/own_sound.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/formats/own_sound.hpp"

namespace openmoo2::app {

struct Session;

// `own-sounds/music` or `own-sounds/sounds` beside the folder of the saves; empty without one. The folder in between is
// ours alone: beside a save folder of the player's choice a `music` could be his collection.
[[nodiscard]] std::filesystem::path own_sounds_folder(const std::filesystem::path& save_dir, bool music);

// Looks into the folders and at the mods now, only at the heads of the files; null = there is nothing, or it is not
// wanted. What cannot be used stands in the small log, once a run, and the game's own sound counts.
struct FoundSounds {
    std::shared_ptr<const audio::OwnSounds> sounds{};
    bool held = false;  // something is there that another program holds: look again later
};
// `patience`: how long held files are waited for, all together.
[[nodiscard]] FoundSounds find_own_sounds(const Options& options, const Session& session,
                                          std::chrono::milliseconds patience = kPatience);

// The first file since the last call that cannot be used; the player hears of one in a run (FileNotices).
struct RefusedSound {
    std::filesystem::path file{};
    formats::SoundFault fault = formats::SoundFault::not_a_sound;
};
[[nodiscard]] std::optional<RefusedSound> take_refused_sound();

// What was found wrong with the sound `name` of the file `file` when it was read to its end in this run (its head can
// be good): for the window Mods (#2605). None = nothing, or the file is another one by now.
[[nodiscard]] std::optional<formats::SoundProblem> found_wrong(const std::filesystem::path& file,
                                                               const std::string& name);

}  // namespace openmoo2::app
