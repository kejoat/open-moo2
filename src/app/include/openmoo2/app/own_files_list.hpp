// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The list of own files in the game (#2979, #2980, docs/design/own-files.md; Remake only): what the finders of sounds,
// pictures and mouse pointers have said about every file, in words for a player. The finders are those the game itself
// uses, so the list cannot say anything else than what is heard and seen.
#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>

#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/app/own_pointers.hpp"
#include "openmoo2/app/own_sounds.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/own_files_screen.hpp"

namespace openmoo2::app {

struct SettingsHost;

// The page of the sounds. `folder` = own-sounds beside the saves; empty = there is none.
[[nodiscard]] ui::OwnFileList own_sound_list(const FoundSounds& found, const std::filesystem::path& folder,
                                             Language language);

// What the page of the pictures is made of.
inline constexpr std::size_t kOwnPictureKinds = 5;  // OwnPicture
struct OwnPicturesSeen {
    bool on = false;           // the switch: else the folders of the scenes were not looked into
    render::Size window{};     // the picture's shape; empty = without Widescreen, where no scene shows an own picture
    bool pointers_on = false;  // the player has chosen his own pictures as mouse pointers
    std::array<OwnPictureFolder, kOwnPictureKinds> scenes{};  // by OwnPicture
    OwnPointers pointers{};
    std::filesystem::path folder{};  // pictures beside the saves; empty = there is none
};
[[nodiscard]] OwnPicturesSeen look_at_all_pictures(const Session& session, const SettingsHost& host);
[[nodiscard]] ui::OwnFileList own_picture_list(const OwnPicturesSeen& seen, Language language);

// The window over the page of the settings. Every opening looks anew, and the game takes over what was found.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_own_files(Session& session,
                                                                                const SettingsHost& host,
                                                                                ui::OwnFilesPage page);

}  // namespace openmoo2::app
