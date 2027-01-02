// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Looks at saves that know which files were held (save_look.hpp).
#include "save_look.hpp"

#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::app {
namespace {

thread_local HeldLooks* held_looks = nullptr;  // who wants to know on this thread; null = nobody

}  // namespace

HeldLooks::HeldLooks() noexcept : outer_(std::exchange(held_looks, this)) {}
HeldLooks::~HeldLooks() {
    held_looks = outer_;
}

void HeldLooks::note(const std::filesystem::path& file) {
    if (held_looks != nullptr) {
        OPENMOO2_LOG_DEBUG("app", "{} is held by another program just now", log::path_str(file));
        held_looks->files_.insert(file);
    }
}

Expected<save::LoadedSave, save::SaveError> look_into_save(const std::filesystem::path& file) {
    auto loaded = [&file] {
        const log::Quiet quiet;  // a look at it is no loading (#448)
        return save::load_save_with_sidecar(file);
    }();
    if (!loaded && loaded.error().code == save::SaveErrorCode::held) {
        HeldLooks::note(file);
    }
    return loaded;
}

}  // namespace openmoo2::app
