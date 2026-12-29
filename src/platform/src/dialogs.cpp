// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/dialogs.hpp"

#include <SDL3/SDL.h>

#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/platform/window.hpp"

namespace openmoo2::platform {

// What the dialog and its callback share.
struct FileDialog::State {
    std::mutex mutex;
    bool busy = false;
    std::optional<DialogAnswer> answer;
    // Kept alive until the callback ran: SDL reads the filters while the dialog is open.
    std::string filter_name;
    std::string patterns;
    SDL_DialogFileFilter filter{};
};

namespace {

// Runs on the thread SDL chooses; `userdata` is a heap copy of the shared state pointer.
void SDLCALL on_dialog_done(void* userdata, const char* const* filelist, int /*filter*/) {
    const std::unique_ptr<std::shared_ptr<FileDialog::State>> holder(
        static_cast<std::shared_ptr<FileDialog::State>*>(userdata));
    FileDialog::State& state = **holder;
    DialogAnswer answer;
    if (filelist == nullptr) {
        answer.error = SDL_GetError();
        OPENMOO2_LOG_WARN("platform", "file dialog failed: {}", answer.error);
    } else if (filelist[0] != nullptr) {
        const std::string_view chosen{filelist[0]};
        answer.path = path_from_text(chosen);
        log::hide_folder(*answer.path);  // also out of the later lines about it (#1338)
        log::hide_folder(answer.path->parent_path());
        OPENMOO2_LOG_INFO("platform", "file dialog: chose {}", chosen);
    } else {
        OPENMOO2_LOG_DEBUG("platform", "file dialog cancelled");
    }
    const std::scoped_lock lock(state.mutex);
    state.busy = false;
    state.answer = std::move(answer);
}

}  // namespace

FileDialog::FileDialog() : state_(std::make_shared<State>()) {}

FileDialog::~FileDialog() = default;

void FileDialog::open_file(Window& parent, std::string_view filter_name, std::string_view patterns,
                           const std::filesystem::path& start) {
    {
        const std::scoped_lock lock(state_->mutex);
        if (state_->busy) {
            OPENMOO2_LOG_DEBUG("platform", "file dialog not opened: one is open already");
            return;
        }
        state_->busy = true;
        state_->answer.reset();
        state_->filter_name = std::string{filter_name};
        state_->patterns = std::string{patterns};
        state_->filter = {.name = state_->filter_name.c_str(), .pattern = state_->patterns.c_str()};
    }
    const std::string location = path_to_text(start);
    OPENMOO2_LOG_INFO("platform", "open file dialog ({}: {}) at '{}'", filter_name, patterns, location);
    parent.on_window_thread([&] {
        SDL_ShowOpenFileDialog(&on_dialog_done, new std::shared_ptr<State>(state_),
                               static_cast<SDL_Window*>(parent.native_handle()), &state_->filter, 1,
                               location.empty() ? nullptr : location.c_str(), false);
    });
}

void FileDialog::open_folder(Window& parent, const std::filesystem::path& start) {
    {
        const std::scoped_lock lock(state_->mutex);
        if (state_->busy) {
            OPENMOO2_LOG_DEBUG("platform", "folder dialog not opened: one is open already");
            return;
        }
        state_->busy = true;
        state_->answer.reset();
    }
    const std::string location = path_to_text(start);
    OPENMOO2_LOG_INFO("platform", "open folder dialog at '{}'", location);
    parent.on_window_thread([&] {
        SDL_ShowOpenFolderDialog(&on_dialog_done, new std::shared_ptr<State>(state_),
                                 static_cast<SDL_Window*>(parent.native_handle()),
                                 location.empty() ? nullptr : location.c_str(), false);
    });
}

bool FileDialog::busy() const {
    const std::scoped_lock lock(state_->mutex);
    return state_->busy;
}

std::optional<DialogAnswer> FileDialog::take() {
    const std::scoped_lock lock(state_->mutex);
    return std::exchange(state_->answer, std::nullopt);
}

void show_error_box(const std::string& title, const std::string& text) {
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), text.c_str(), nullptr)) {
        OPENMOO2_LOG_WARN("platform", "the box about the failed start cannot be shown: {}", SDL_GetError());
    }
}

}  // namespace openmoo2::platform
