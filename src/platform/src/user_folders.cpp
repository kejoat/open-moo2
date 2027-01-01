// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/user_folders.hpp"

#include <SDL3/SDL_filesystem.h>

namespace openmoo2::platform {

std::string user_pictures_folder() {
    const char* const folder = SDL_GetUserFolder(SDL_FOLDER_PICTURES);  // SDL keeps it
    return folder == nullptr ? std::string{} : std::string{folder};
}

}  // namespace openmoo2::platform
