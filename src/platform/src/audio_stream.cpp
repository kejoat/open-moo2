// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/audio_stream.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/audio/limiter.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"

namespace openmoo2::platform {
namespace {
// SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK expands to a C-style cast (-Werror=old-style-cast): typed constant instead.
constexpr SDL_AudioDeviceID kDefaultPlayback = 0xFFFFFFFFU;

// SDL cuts the sum off at full scale after every single stream it adds, before anybody can look at it. So the streams
// of a SoundOutput are this much quieter, and the limiter gets the sum back as it should be. A power of two: nothing is
// rounded.
constexpr float kHeadroom = 64.0F;

// Starts SDL's sound; every caller that got true gives its share back.
bool start_sound() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        return true;
    }
    OPENMOO2_LOG_WARN("platform", "SDL_InitSubSystem(audio) failed: {}; playing without sound", SDL_GetError());
    return false;
}

struct NamedDevice {
    SDL_AudioDeviceID id = 0;
    std::string name{};
};

// What the system has now; the sound library keeps this list by itself.
std::vector<NamedDevice> devices_now() {
    std::vector<NamedDevice> out;
    if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0) {
        return out;
    }
    int count = 0;
    const std::unique_ptr<SDL_AudioDeviceID, decltype(&SDL_free)> ids{SDL_GetAudioPlaybackDevices(&count), SDL_free};
    if (!ids) {
        OPENMOO2_LOG_DEBUG("platform", "no list of sound devices: {}", SDL_GetError());
        return out;
    }
    for (const SDL_AudioDeviceID id : std::span{ids.get(), static_cast<std::size_t>(std::max(count, 0))}) {
        if (const char* const name = SDL_GetAudioDeviceName(id); name != nullptr) {
            out.push_back({id, name});
        }
    }
    return out;
}
}  // namespace

std::vector<std::string> sound_devices() {
    std::vector<std::string> out;
    for (NamedDevice& device : devices_now()) {
        if (std::ranges::find(out, device.name) == out.end()) {
            out.push_back(std::move(device.name));
        }
    }
    return out;
}

// The one device of a SoundOutput. The limiter is the sound thread's alone while the device is open.
struct SoundOutput::Device {
    SDL_AudioDeviceID id = 0;
    std::string wanted{};                     // the name the player has chosen, empty = the default
    SDL_AudioDeviceID on = kDefaultPlayback;  // the device in the system that `id` was opened on
    bool subsystem = false;
    audio::Limiter limiter{};
    // The sounds with a place: all of them together are one more stream of this device, which asks for its samples.
    std::filesystem::path library{};
    bool tried = false;  // to load it
    std::unique_ptr<SpatialMixer> mixer{};
    bool broken = false;  // it refused something: from then on our own places. The mixer stays, voices refer to it
    SDL_AudioStream* placed = nullptr;
    std::array<float, 1024 * SpatialMixer::kChannels> piece{};  // the sound thread's

    Device() { all().push_back(this); }
    ~Device() {
        std::erase(all(), this);
        leave();
    }
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    static void SDLCALL limit(void* limiter, const SDL_AudioSpec* spec, float* samples, int bytes) {
        const std::span<float> mix{samples, static_cast<std::size_t>(bytes) / sizeof(float)};
        for (float& sample : mix) {
            sample *= kHeadroom;
        }
        static_cast<audio::Limiter*>(limiter)->process(mix, static_cast<std::size_t>(spec->channels),
                                                       static_cast<std::uint32_t>(spec->freq));
    }
    // The sound thread asks for so many bytes more.
    static void SDLCALL give_placed(void* self, SDL_AudioStream* stream, int more, int /*in_all*/) {
        Device& device = *static_cast<Device*>(self);
        constexpr std::size_t kFrame = SpatialMixer::kChannels * sizeof(float);
        std::size_t frames = more > 0 ? (static_cast<std::size_t>(more) + kFrame - 1) / kFrame : 0;
        while (frames > 0) {
            const std::size_t now = std::min(frames, device.piece.size() / SpatialMixer::kChannels);
            const std::span<float> samples = std::span{device.piece}.first(now * SpatialMixer::kChannels);
            device.mixer->render(samples);
            if (!SDL_PutAudioStreamData(stream, samples.data(), static_cast<int>(samples.size_bytes()))) {
                return;
            }
            frames -= now;
        }
    }
    // Lets the sounds with a place be heard; false: no library or no device.
    [[nodiscard]] bool open_placed() {
        if (!mixer || broken || !open()) {
            return false;
        }
        if (placed != nullptr) {
            return true;
        }
        const SDL_AudioSpec spec{SDL_AUDIO_F32, static_cast<int>(SpatialMixer::kChannels),
                                 static_cast<int>(SpatialMixer::kRate)};
        placed = SDL_CreateAudioStream(&spec, &spec);
        if (placed == nullptr || !SDL_SetAudioStreamGain(placed, 1.0F / kHeadroom) ||
            !SDL_SetAudioStreamGetCallback(placed, give_placed, this) || !SDL_BindAudioStream(id, placed)) {
            OPENMOO2_LOG_WARN("platform", "no stream for the sounds with a place: {}", SDL_GetError());
            close_placed();
            return false;
        }
        return true;
    }
    void close_placed() {
        SDL_DestroyAudioStream(placed);  // waits until the sound thread is out of give_placed()
        placed = nullptr;
    }
    void give_up() {
        if (!std::exchange(broken, true)) {
            OPENMOO2_LOG_WARN("platform",
                              "the sound library is not used any more: sounds have their place from left to "
                              "right only");
        }
    }
    void listen(audio::Listening how) {
        if (!mixer) {
            if (!std::exchange(tried, true) && !library.empty()) {
                mixer = SpatialMixer::open(library, how);
            }
            return;
        }
        if (broken || mixer->listening() == how) {
            return;
        }
        // The sound thread goes on with everything else meanwhile.
        SDL_UnbindAudioStream(placed);
        if (!mixer->listen(how)) {
            give_up();
            close_placed();
        }
        if (placed != nullptr && !SDL_BindAudioStream(id, placed)) {
            OPENMOO2_LOG_WARN("platform", "the sounds with a place are not heard again: {}", SDL_GetError());
            close_placed();
        }
    }
    [[nodiscard]] bool open() {
        if (id != 0) {
            return true;
        }
        subsystem = subsystem || start_sound();
        if (!subsystem) {
            return false;
        }
        on = target();
        id = SDL_OpenAudioDevice(on, nullptr);
        if (id == 0 && on != kDefaultPlayback) {
            OPENMOO2_LOG_WARN("platform", "sound device '{}' cannot be opened: {}; taking the default", wanted,
                              SDL_GetError());
            on = kDefaultPlayback;
            id = SDL_OpenAudioDevice(on, nullptr);
        }
        if (id == 0) {
            OPENMOO2_LOG_WARN("platform", "SDL_OpenAudioDevice failed: {}; playing without sound", SDL_GetError());
            return false;
        }
        limiter = {};
        if (!SDL_SetAudioPostmixCallback(id, limit, &limiter)) {
            // Without it the streams would be nearly silent.
            OPENMOO2_LOG_WARN("platform", "SDL_SetAudioPostmixCallback failed: {}; playing without sound",
                              SDL_GetError());
            SDL_CloseAudioDevice(id);
            id = 0;
            return false;
        }
        OPENMOO2_LOG_INFO("platform", "sound output on {}",
                          on == kDefaultPlayback ? "the default device" : "'" + wanted + "'");
        return true;
    }
    // The device that counts now.
    [[nodiscard]] SDL_AudioDeviceID target() const {
        if (wanted.empty()) {
            return kDefaultPlayback;
        }
        const std::vector<NamedDevice> all = devices_now();
        const auto at = std::ranges::find(all, wanted, &NamedDevice::name);
        return at == all.end() ? kDefaultPlayback : at->id;
    }
    void leave() {
        close_placed();
        if (id != 0) {
            SDL_CloseAudioDevice(id);  // waits until the sound thread is out of limit()
            id = 0;
        }
        if (std::exchange(subsystem, false)) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
    }
    static std::vector<Device*>& all() {
        static std::vector<Device*> devices;
        return devices;
    }
};

SoundOutput::SoundOutput(std::filesystem::path spatial_library) : device_(std::make_shared<Device>()) {
    device_->library = std::move(spatial_library);
}

std::unique_ptr<audio::AudioSink> SoundOutput::stream() const {
    return std::make_unique<AudioStream>(device_);
}

// One SDL stream, on a device of its own or on that of a SoundOutput; there it can also be a voice of the library for a
// sound with a place.
struct AudioStream::Impl {
    std::shared_ptr<SoundOutput::Device> shared{};
    struct Place {
        audio::EffectPlace at{};
        std::uint32_t rate = 0;
    };
    std::unique_ptr<SpatialMixer::Voice> voice{};  // kept for the next one
    std::optional<Place> place{};                  // the voice sounds, not the stream
    SDL_AudioStream* stream = nullptr;
    bool subsystem = false;
    int gain = 100;  // percent

    void apply_gain() const {
        if (place) {
            voice->set_volume(gain);
        }
        const float whole = shared ? 1.0F / kHeadroom : 1.0F;
        if (stream != nullptr && !SDL_SetAudioStreamGain(stream, whole * static_cast<float>(gain) / 100.0F)) {
            OPENMOO2_LOG_WARN("platform", "SDL_SetAudioStreamGain({} %) failed: {}", gain, SDL_GetError());
        }
    }
    void close_stream() {
        if (std::exchange(place, std::nullopt)) {
            voice->stop();
        }
        if (stream != nullptr) {
            SDL_DestroyAudioStream(stream);  // also closes the device it opened, but not a shared one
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
    [[nodiscard]] bool open_alone(const SDL_AudioSpec& spec) {
        stream = SDL_OpenAudioDeviceStream(kDefaultPlayback, &spec, nullptr, nullptr);
        if (stream == nullptr) {
            OPENMOO2_LOG_WARN("platform",
                              "SDL_OpenAudioDeviceStream failed ({} Hz, {} channels): {}; playing without sound",
                              spec.freq, spec.channels, SDL_GetError());
            return false;
        }
        apply_gain();
        if (!SDL_ResumeAudioStreamDevice(stream)) {
            OPENMOO2_LOG_WARN("platform", "SDL_ResumeAudioStreamDevice failed: {}", SDL_GetError());
            close_stream();
            return false;
        }
        return true;
    }
    [[nodiscard]] bool open_shared(const SDL_AudioSpec& spec) {
        if (!shared->open()) {
            return false;
        }
        stream = SDL_CreateAudioStream(&spec, &spec);
        if (stream != nullptr) {
            apply_gain();  // before the device hears it
        }
        if (stream == nullptr || !SDL_BindAudioStream(shared->id, stream)) {
            OPENMOO2_LOG_WARN("platform", "no stream on the sound output ({} Hz, {} channels): {}", spec.freq,
                              spec.channels, SDL_GetError());
            close_stream();
            return false;
        }
        return true;
    }
    // All of the program; only the main thread has streams.
    static std::vector<Impl*>& all() {
        static std::vector<Impl*> streams;
        return streams;
    }
};

void SoundOutput::choose(std::string name) const {
    device_->wanted = std::move(name);
}

void SoundOutput::listen(std::optional<audio::Listening> how) const {
    if (!how) {
        return;
    }
    device_->listen(*how);
    if (!device_->broken) {
        return;
    }
    for (AudioStream::Impl* const one : AudioStream::Impl::all()) {
        if (one->shared == device_ && one->place) {
            one->close_stream();  // it would never end
        }
    }
}

bool SoundOutput::lost() const {
    if (device_->id == 0 || device_->on == kDefaultPlayback) {
        return false;
    }
    const std::vector<NamedDevice> all = devices_now();
    return std::ranges::find(all, device_->on, &NamedDevice::id) == all.end();
}

void SoundOutput::move() const {
    if (device_->id == 0 || device_->target() == device_->on) {
        return;
    }
    std::vector<SDL_AudioStream*> streams;
    if (device_->placed != nullptr) {
        streams.push_back(device_->placed);
    }
    for (const AudioStream::Impl* const one : AudioStream::Impl::all()) {
        if (one->shared == device_ && one->stream != nullptr) {
            streams.push_back(one->stream);
        }
    }
    const int count = static_cast<int>(streams.size());
    SDL_UnbindAudioStreams(streams.data(), count);
    SDL_CloseAudioDevice(device_->id);  // the limiter belongs to one device at a time
    device_->id = 0;
    if (device_->open() && (count == 0 || SDL_BindAudioStreams(device_->id, streams.data(), count))) {
        return;
    }
    OPENMOO2_LOG_WARN("platform", "no device takes the {} running sounds: {}", count, SDL_GetError());
    for (AudioStream::Impl* const one : AudioStream::Impl::all()) {
        if (one->shared == device_) {
            one->close_stream();
        }
    }
    device_->close_placed();
}

AudioStream::AudioStream() : impl_(std::make_unique<Impl>()) {
    Impl::all().push_back(impl_.get());
}

AudioStream::AudioStream(std::shared_ptr<SoundOutput::Device> shared) : AudioStream() {
    impl_->shared = std::move(shared);
}

AudioStream::~AudioStream() {
    std::erase(Impl::all(), impl_.get());
    impl_->leave();
}

bool AudioStream::open(const audio::PcmFormat& format) {
    close();
    impl_->subsystem = impl_->subsystem || start_sound();
    if (!impl_->subsystem) {
        return false;
    }
    const SDL_AudioSpec spec{format.kind == audio::SampleKind::f32 ? SDL_AUDIO_F32 : SDL_AUDIO_U8,
                             static_cast<int>(format.channels), static_cast<int>(format.rate)};
    if (!(impl_->shared ? impl_->open_shared(spec) : impl_->open_alone(spec))) {
        return false;
    }
    OPENMOO2_LOG_TRACE("platform", "audio stream open: {} Hz, {} channels", format.rate, format.channels);
    return true;
}

bool AudioStream::open_at(const audio::PcmFormat& format, const audio::EffectPlace& place) {
    close();
    if (!impl_->shared || !impl_->shared->mixer || format.kind != audio::SampleKind::f32 || format.channels != 1) {
        return false;
    }
    impl_->subsystem = impl_->subsystem || start_sound();
    if (!impl_->subsystem || !impl_->shared->open_placed()) {
        return false;
    }
    if (!impl_->voice) {
        impl_->voice = impl_->shared->mixer->voice();
    }
    impl_->place = {place, format.rate};
    return true;
}

void AudioStream::queue(std::span<const std::uint8_t> samples) {
    if (impl_->place) {
        std::vector<float> sound(samples.size() / sizeof(float));
        if (!sound.empty()) {
            std::memcpy(sound.data(), samples.data(), sound.size() * sizeof(float));
            if (!impl_->voice->play(sound, impl_->place->rate, impl_->place->at, impl_->gain)) {
                impl_->shared->give_up();  // this sound is lost, the next one gets our own sides
                close();
            }
        }
        return;
    }
    if (impl_->stream == nullptr || samples.empty()) {
        return;
    }
    if (!SDL_PutAudioStreamData(impl_->stream, samples.data(), static_cast<int>(samples.size()))) {
        OPENMOO2_LOG_WARN("platform", "SDL_PutAudioStreamData failed ({} bytes): {}", samples.size(), SDL_GetError());
    }
}

std::size_t AudioStream::queued_bytes() const {
    if (impl_->place) {
        return impl_->voice->left() * sizeof(float);
    }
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
    return impl_->stream != nullptr || impl_->place;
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
    for (SoundOutput::Device* const device : SoundOutput::Device::all()) {
        device->leave();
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
