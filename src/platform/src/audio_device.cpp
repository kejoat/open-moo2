// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/audio_device.hpp"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

#include "openmoo2/core/log.hpp"
#include "sound_share.hpp"

namespace openmoo2::platform {
namespace {

// SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK expands to a C-style cast, which -Wold-style-cast rejects on gcc/clang.
constexpr SDL_AudioDeviceID kDefaultPlaybackDevice = 0xFFFFFFFFu;

// Plays one clip at a time on the default device.
class SdlAudioDevice final : public audio::AudioDevice {
public:
    SdlAudioDevice() = default;
    ~SdlAudioDevice() override {
        close_stream();
        if (inited_) {
            detail::give_back_sound();
        }
    }

    // False with the SDL error when the audio subsystem cannot start.
    bool init(std::string& error) {
        if (!detail::take_sound()) {
            error = std::format("SDL_InitSubSystem(SDL_INIT_AUDIO) failed: {}", SDL_GetError());
            return false;
        }
        inited_ = true;
        return true;
    }

    bool play(const audio::PcmClip& clip, std::string& error) override {
        OPENMOO2_LOG_DEBUG("platform", "sound device: play {} Hz, {} channels, {} bits, {} bytes", clip.rate,
                           clip.channels, clip.bits, clip.data.size());
        close_stream();
        SDL_AudioSpec spec{};
        spec.format = clip.bits == 8 ? SDL_AUDIO_U8 : SDL_AUDIO_S16LE;
        spec.channels = clip.channels;
        spec.freq = static_cast<int>(clip.rate);
        stream_ = SDL_OpenAudioDeviceStream(kDefaultPlaybackDevice, &spec, nullptr, nullptr);
        if (stream_ == nullptr) {
            error = std::format("SDL_OpenAudioDeviceStream({} Hz, {} channels, {} bits) failed: {}", clip.rate,
                                clip.channels, clip.bits, SDL_GetError());
            return false;
        }
        if (!SDL_PutAudioStreamData(stream_, clip.data.data(), static_cast<int>(clip.data.size())) ||
            !SDL_FlushAudioStream(stream_) || !SDL_ResumeAudioStreamDevice(stream_)) {
            error = std::format("playing {} bytes failed: {}", clip.data.size(), SDL_GetError());
            close_stream();
            return false;
        }
        return true;
    }

    void stop() override { close_stream(); }

    [[nodiscard]] bool playing() const override {
        return stream_ != nullptr &&
               (SDL_GetAudioStreamQueued(stream_) > 0 || SDL_GetAudioStreamAvailable(stream_) > 0);
    }
    [[nodiscard]] bool muted() const override { return false; }

private:
    void close_stream() {
        if (stream_ != nullptr) {
            SDL_DestroyAudioStream(stream_);
            stream_ = nullptr;
        }
    }

    SDL_AudioStream* stream_ = nullptr;
    bool inited_ = false;
};

}  // namespace

bool mute_requested_by_environment() {
    const char* v = SDL_getenv("OPENMOO2_MUTE");
    return v != nullptr && *v != '\0' && std::string_view{v} != "0";
}

std::unique_ptr<audio::AudioDevice> open_audio_device(const AudioOptions& options) {
    if (options.muted || mute_requested_by_environment()) {
        OPENMOO2_LOG_DEBUG("platform", "sound device: muted, nothing is played");
        return std::make_unique<audio::NullAudioDevice>();
    }
    if (options.dummy_driver) {
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    }
    OPENMOO2_LOG_DEBUG("platform", "sound device: opening, dummy driver={}", options.dummy_driver);
    auto device = std::make_unique<SdlAudioDevice>();
    std::string error;
    if (!device->init(error)) {
        OPENMOO2_LOG_WARN("platform", "no sound device, staying silent: {}", error);
        return std::make_unique<audio::NullAudioDevice>();
    }
    return device;
}

}  // namespace openmoo2::platform
