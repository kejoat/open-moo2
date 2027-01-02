// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Looks at saves that know which files were held (save_look.hpp).
#include "save_look.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::app {
namespace {

thread_local HeldLooks* held_looks = nullptr;           // who wants to know on this thread; null = nobody
thread_local std::set<std::filesystem::path> given_up;  // held for a whole second, and not free since

}  // namespace

HeldLooks::HeldLooks() noexcept : outer_(std::exchange(held_looks, this)) {}
HeldLooks::~HeldLooks() {
    held_looks = outer_;
}

void HeldLooks::note(const std::filesystem::path& file, bool held) {
    if (!held) {
        given_up.erase(file);
    } else if (held_looks != nullptr) {
        OPENMOO2_LOG_DEBUG("app", "{} is held by another program just now", log::path_str(file));
        held_looks->files_.insert(file);
    }
}

void HeldLooks::told(const std::filesystem::path& file) {
    given_up.erase(file);
}

bool HeldLooks::worth_waiting() const {
    return std::ranges::any_of(files_, [](const auto& file) { return !given_up.contains(file); });
}

void HeldLooks::give_up() const {
    given_up.insert(files_.begin(), files_.end());
}

Expected<save::LoadedSave, save::SaveError> look_into_save(const std::filesystem::path& file) {
    auto loaded = [&file] {
        const log::Quiet quiet;  // a look at it is no loading (#448)
        return save::load_save_with_sidecar(file);
    }();
    HeldLooks::note(file, !loaded && loaded.error().code == save::SaveErrorCode::held);
    return loaded;
}

}  // namespace openmoo2::app
