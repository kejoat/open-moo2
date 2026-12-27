// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/sound_trial.hpp"

#include <SDL3/SDL.h>

#include <utility>

#include "openmoo2/audio/stream.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/audio_stream.hpp"

namespace openmoo2::platform {

struct SoundTrial::Impl {
    using Clock = std::chrono::steady_clock;

    std::vector<std::string> command{};  // empty: this program
    std::chrono::milliseconds limit{3000};
    SDL_Process* process = nullptr;
    Clock::time_point began{};
    bool ended = false;  // it took too long; its end is still to come

    [[nodiscard]] bool begin() {
        std::vector<std::string> words = command;
        if (words.empty()) {
            const char* kind = SDL_GetCurrentAudioDriver();
            kind = kind != nullptr ? kind : SDL_GetHint(SDL_HINT_AUDIO_DRIVER);
            words = {"/proc/self/exe", std::string{kSoundCheckOption}, kind != nullptr ? kind : ""};
        }
        std::vector<const char*> args;
        for (const std::string& word : words) {
            args.push_back(word.c_str());
        }
        args.push_back(nullptr);
        process = SDL_CreateProcess(args.data(), false);
        if (process == nullptr) {
            OPENMOO2_LOG_WARN("platform", "the sound server cannot be tried: {}", SDL_GetError());
        }
        began = Clock::now();
        ended = false;
        return process != nullptr;
    }
    void end() {
        if (process != nullptr && !SDL_KillProcess(process, true)) {
            OPENMOO2_LOG_DEBUG("platform", "trial of the sound server: {}", SDL_GetError());
        }
    }
};

SoundTrial::SoundTrial() : impl_(std::make_unique<Impl>()) {}

SoundTrial::SoundTrial(std::vector<std::string> command, std::chrono::milliseconds limit)
    : impl_(std::make_unique<Impl>()) {
    impl_->command = std::move(command);
    impl_->limit = limit;
}

SoundTrial::~SoundTrial() {
    impl_->end();
    SDL_DestroyProcess(impl_->process);
}

SoundAnswer SoundTrial::look() {
    if (impl_->process == nullptr) {
        return impl_->begin() ? SoundAnswer::waiting : SoundAnswer::no;
    }
    int code = 1;
    if (SDL_WaitProcess(impl_->process, false, &code)) {
        SDL_DestroyProcess(std::exchange(impl_->process, nullptr));
        OPENMOO2_LOG_DEBUG("platform", "trial of the sound server: exit code {}{}", code,
                           impl_->ended ? ", it took too long" : "");
        return code == 0 && !impl_->ended ? SoundAnswer::yes : SoundAnswer::no;
    }
    if (!impl_->ended && Impl::Clock::now() - impl_->began > impl_->limit) {
        impl_->ended = true;
        impl_->end();
    }
    return SoundAnswer::waiting;
}

int sound_check(const std::string& kind) {
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_CRITICAL);
    if (!kind.empty()) {  // refused when the player's SDL_AUDIO_DRIVER names one: that counts, as in the game
        static_cast<void>(SDL_SetHint(SDL_HINT_AUDIO_DRIVER, kind.c_str()));
    }
    AudioStream stream;
    return stream.open({.rate = 22050, .channels = 1}) ? 0 : 1;
}

}  // namespace openmoo2::platform
