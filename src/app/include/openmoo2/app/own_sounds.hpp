// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which files take the place of the game's music and sounds (#1883, docs/design/own-sounds.md): those of the
// switched-on mods in their order, then the player's own in the folder `own-sounds` beside that of the saves.
// Remake only, behind the setting `own_sounds`; Classic looks into no folder.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/options.hpp"
#include "openmoo2/audio/own_sound.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/package/problem.hpp"

namespace openmoo2::app {

struct Session;

// `own-sounds/music` or `own-sounds/sounds` beside the folder of the saves; empty without one. The folder in between is
// ours alone: beside a save folder of the player's choice a `music` could be his collection.
[[nodiscard]] std::filesystem::path own_sounds_folder(const std::filesystem::path& save_dir, bool music);

// What became of one file at a look, for the list in the game (#2979, own_files_list.hpp).
struct SoundFile {
    enum class State : std::uint8_t {
        counts,
        covered,  // it is good, but another one counts for its sound: `by`
        refused,
        held,  // not now: another program has it, or it is still being written
    };
    State state = State::counts;
    std::filesystem::path file{};
    std::string inside{};                        // of a mod: the name of the sound in it
    package::Said mod{};                         // its title; empty = a file of the player's folder
    const formats::SoundPlace* place = nullptr;  // null = none, or a whole mod that does not count
    formats::SoundProblem why{};                 // of a refused one; the sentence may be missing
    std::size_t by = 0;                          // place in FoundSounds::files
};

// Looks into the folders and at the mods now, only at the heads of the files; null = there is nothing, or it is not
// wanted. What cannot be used stands in the small log, once a run, and the game's own sound counts.
struct FoundSounds {
    std::shared_ptr<const audio::OwnSounds> sounds{};
    bool held = false;               // something is there that another program holds: look again later
    bool looked = false;             // else it was not wanted (Classic, the switch), and nothing was looked at
    std::vector<SoundFile> files{};  // every file that could have been meant, used or not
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
