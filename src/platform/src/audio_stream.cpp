// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/audio_stream.hpp"

#include <SDL3/SDL.h>

#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/log.hpp"

namespace openmoo2::platform {
namespace {
// SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK expands to a C-style cast (-Werror=old-style-cast): typed constant instead.
constexpr SDL_AudioDeviceID kDefaultPlayback = 0xFFFFFFFFU;
}  // namespace

// One SDL stream on the default device.
struct AudioStream::Impl {
    SDL_AudioStream* stream = nullptr;
    bool subsystem = false;
    int gain = 100;  // percent

    void apply_gain() const {
        if (stream != nullptr && !SDL_SetAudioStreamGain(stream, static_cast<float>(gain) / 100.0F)) {
            OPENMOO2_LOG_WARN("platform", "SDL_SetAudioStreamGain({} %) failed: {}", gain, SDL_GetError());
        }
    }
    void close_stream() {
        if (stream != nullptr) {
            SDL_DestroyAudioStream(stream);  // also closes the device it opened
            stream = nullptr;
        }
    }
    // Closes the stream and gives back its share of the connection; the last one ends it.
    void leave() {
        close_stream();
        if (subsystem) {
            OPENMOO2_LOG_DEBUG("platform", "audio stream: the audio subsystem stops");
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            subsystem = false;
        }
    }
    // All of the program; only the main thread has streams.
    static std::vector<Impl*>& all() {
        static std::vector<Impl*> streams;
        return streams;
    }
};

AudioStream::AudioStream() : impl_(std::make_unique<Impl>()) {
    Impl::all().push_back(impl_.get());
}

AudioStream::~AudioStream() {
    std::erase(Impl::all(), impl_.get());
    impl_->leave();
}

bool AudioStream::open(const audio::PcmFormat& format) {
    close();
    if (!impl_->subsystem) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            OPENMOO2_LOG_WARN("platform", "SDL_InitSubSystem(audio) failed: {}; playing without sound", SDL_GetError());
            return false;
        }
        impl_->subsystem = true;
    }
    const SDL_AudioSpec spec{SDL_AUDIO_U8, static_cast<int>(format.channels), static_cast<int>(format.rate)};
    impl_->stream = SDL_OpenAudioDeviceStream(kDefaultPlayback, &spec, nullptr, nullptr);
    if (impl_->stream == nullptr) {
        OPENMOO2_LOG_WARN("platform",
                          "SDL_OpenAudioDeviceStream failed ({} Hz, {} channels): {}; playing without sound",
                          format.rate, format.channels, SDL_GetError());
        return false;
    }
    impl_->apply_gain();
    if (!SDL_ResumeAudioStreamDevice(impl_->stream)) {
        OPENMOO2_LOG_WARN("platform", "SDL_ResumeAudioStreamDevice failed: {}", SDL_GetError());
        impl_->close_stream();
        return false;
    }
    OPENMOO2_LOG_TRACE("platform", "audio stream open: {} Hz, {} channels", format.rate, format.channels);
    return true;
}

void AudioStream::queue(std::span<const std::uint8_t> samples) {
    if (impl_->stream == nullptr || samples.empty()) {
        return;
    }
    if (!SDL_PutAudioStreamData(impl_->stream, samples.data(), static_cast<int>(samples.size()))) {
        OPENMOO2_LOG_WARN("platform", "SDL_PutAudioStreamData failed ({} bytes): {}", samples.size(), SDL_GetError());
    }
}

std::size_t AudioStream::queued_bytes() const {
    if (impl_->stream == nullptr) {
        return 0;
    }
    // While it converts the rate, SDL keeps the last seven frames back: it needs what comes after them. When nothing
    // more comes they are never played, and the sound would count as playing for ever (SDL_GetAudioStreamQueued stays
    // at them). So a stream that has nothing to give any more is empty.
    if (SDL_GetAudioStreamAvailable(impl_->stream) == 0) {
        return 0;
    }
    const int n = SDL_GetAudioStreamQueued(impl_->stream);
    return n > 0 ? static_cast<std::size_t>(n) : 0;
}

bool AudioStream::is_clock() const noexcept {
    return impl_->stream != nullptr;
}

bool AudioStream::set_gain(int percent) noexcept {
    impl_->gain = percent;
    impl_->apply_gain();
    return true;
}

void AudioStream::close() {
    impl_->close_stream();
}

void AudioStream::drop_all() {
    for (Impl* const stream : Impl::all()) {
        stream->leave();
    }
}

void drop_sound_connection() {
    // Without the name SDL would take the next kind that answers while the server starts, such as the bare sound card,
    // and keep the server from it.
    if (const char* const kind = SDL_GetCurrentAudioDriver()) {
        const std::string name = kind;
        if (!SDL_SetHint(SDL_HINT_AUDIO_DRIVER, name.c_str())) {
            OPENMOO2_LOG_DEBUG("platform", "the sound server's kind '{}' is not kept: {}", name, SDL_GetError());
        }
    }
    AudioStream::drop_all();
}

}  // namespace openmoo2::platform
