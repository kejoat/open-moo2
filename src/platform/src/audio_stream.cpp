// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/audio_stream.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/audio/limiter.hpp"
#include "openmoo2/audio/rear_music.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"
#include "sound_share.hpp"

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
    if (detail::take_sound()) {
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

// The device of this name, else the default.
SDL_AudioDeviceID device_of(const std::string& name) {
    if (name.empty()) {
        return kDefaultPlayback;
    }
    const std::vector<NamedDevice> all = devices_now();
    const auto at = std::ranges::find(all, name, &NamedDevice::name);
    return at == all.end() ? kDefaultPlayback : at->id;
}

std::string name_of_default() {
    const char* const name = SDL_GetAudioDeviceName(kDefaultPlayback);
    return name != nullptr ? name : std::string{};
}

int channels_of_device(SDL_AudioDeviceID id) {
    SDL_AudioSpec spec{};
    return SDL_GetAudioDeviceFormat(id, &spec, nullptr) ? spec.channels : 2;
}
}  // namespace

int sound_channels(const std::string& name) {
    return (SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0 ? 2 : channels_of_device(device_of(name));
}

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
    std::function<std::string()> default_name{};
    std::string default_then{};  // the default's name when `id` was opened
    float share = 1.0F;          // SoundOutput::front()
    bool subsystem = false;
    audio::Limiter limiter{};
    // The sounds with a place: all of them together are one more stream of this device, which asks for its samples.
    std::filesystem::path library{};
    bool tried = false;  // to load it
    std::unique_ptr<SpatialMixer> mixer{};
    bool broken = false;  // it refused something: from then on our own places. The mixer stays, voices refer to it
    SDL_AudioStream* placed = nullptr;
    std::array<float, 1024 * SpatialMixer::kMostChannels> piece{};  // the sound thread's
    // What the player wishes; what comes of it depends on the device.
    std::optional<audio::Listening> places{};
    std::optional<audio::Listening> rear{};
    audio::Room room = audio::Room::none;
    float echo = 0.0F;  // how strong that of the room is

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
        const std::size_t channels = device.mixer->channels();
        const std::size_t frame = channels * sizeof(float);
        std::size_t frames = more > 0 ? (static_cast<std::size_t>(more) + frame - 1) / frame : 0;
        while (frames > 0) {
            const std::size_t now = std::min(frames, device.piece.size() / channels);
            const std::span<float> samples = std::span{device.piece}.first(now * channels);
            device.mixer->render(samples);
            if (!SDL_PutAudioStreamData(stream, samples.data(), static_cast<int>(samples.size_bytes()))) {
                return;
            }
            frames -= now;
        }
    }
    // Lets the sounds with a place be heard; false: no library or no device.
    [[nodiscard]] bool open_placed() {
        if (!mixer || !open() || broken) {
            return false;
        }
        if (placed != nullptr) {
            return true;
        }
        const SDL_AudioSpec spec = placed_format();
        placed = SDL_CreateAudioStream(&spec, &spec);
        if (placed == nullptr || !SDL_SetAudioStreamGain(placed, share / kHeadroom) ||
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
    [[nodiscard]] SDL_AudioSpec placed_format() const {
        return {SDL_AUDIO_F32, static_cast<int>(mixer->channels()), static_cast<int>(SpatialMixer::kRate)};
    }
    // What a wish comes to on the device that is open; before that two speakers.
    [[nodiscard]] audio::Listening fitting(audio::Listening wish) const {
        return audio::listening_on(wish, id != 0 ? channels_of_device(id) : 2);
    }
    // How many channels music needs that comes from behind, too; 0 = it stays as it is.
    [[nodiscard]] std::size_t rear_channels() const {
        const std::size_t channels = rear ? audio::channels_of(fitting(*rear)) : 0;
        return channels > 2 ? channels : 0;
    }
    void load(audio::Listening how) {
        if (!mixer && !std::exchange(tried, true) && !library.empty()) {
            mixer = SpatialMixer::open(library, how);
        }
    }
    // Loads the library when there are to be places, and lets it play for the speakers there are.
    void fit_places() {
        if (!places && echo <= 0.0F) {
            return;
        }
        const audio::Listening how = fitting(places.value_or(audio::Listening::speakers));
        if (!mixer) {
            load(how);
            return;
        }
        if (broken || mixer->listening() == how) {
            return;
        }
        // The sound thread goes on with everything else meanwhile.
        const bool bound = placed != nullptr && SDL_GetAudioStreamDevice(placed) != 0;
        SDL_UnbindAudioStream(placed);
        if (!mixer->listen(how)) {
            give_up();
            close_placed();
        }
        if (placed == nullptr) {
            return;
        }
        const SDL_AudioSpec spec = placed_format();
        if (!SDL_SetAudioStreamFormat(placed, &spec, nullptr) || (bound && !SDL_BindAudioStream(id, placed))) {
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
        default_then = default_name();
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
        OPENMOO2_LOG_INFO("platform", "sound output on {}, {} channels",
                          on == kDefaultPlayback ? "the default device" : "'" + wanted + "'", channels_of_device(id));
        fit_places();
        return true;
    }
    // Another device is the default now. SDL has gone there, but asked it for as many channels as our streams have, and
    // the sound servers of Linux agree to everything: only a device that is opened anew says how many speakers it has.
    [[nodiscard]] bool default_changed() const { return on == kDefaultPlayback && default_name() != default_then; }
    // The device that counts now.
    [[nodiscard]] SDL_AudioDeviceID target() const { return device_of(wanted); }
    void leave() {
        close_placed();
        if (id != 0) {
            SDL_CloseAudioDevice(id);  // waits until the sound thread is out of limit()
            id = 0;
        }
        if (std::exchange(subsystem, false)) {
            detail::give_back_sound();
        }
    }
    static std::vector<Device*>& all() {
        static std::vector<Device*> devices;
        return devices;
    }
};

SoundOutput::SoundOutput(std::filesystem::path spatial_library, std::function<std::string()> default_name)
    : device_(std::make_shared<Device>()) {
    device_->library = std::move(spatial_library);
    device_->default_name = default_name ? std::move(default_name) : name_of_default;
}

std::unique_ptr<audio::AudioSink> SoundOutput::stream() const {
    return std::make_unique<AudioStream>(device_);
}

std::unique_ptr<audio::AudioSink> SoundOutput::music_stream() const {
    auto stream = std::make_unique<AudioStream>(device_);
    stream->is_music();
    return stream;
}

// Lets the music in a stream come from behind, too: this one stands on the device in its place and takes its samples
// from there.
struct RearStream {
    SDL_AudioStream* music = nullptr;
    SDL_AudioStream* out = nullptr;
    std::size_t channels = 0;
    // The sound thread's.
    audio::RearMusic rear{};
    std::array<float, std::size_t{512} * 2> stereo{};
    std::array<float, 512 * SpatialMixer::kMostChannels> all{};

    // `out` stays null when SDL refuses.
    RearStream(SDL_AudioStream* of, std::size_t count) : music(of), channels(count) {
        const SDL_AudioSpec from{SDL_AUDIO_F32, 2, static_cast<int>(audio::RearMusic::kRate)};
        const SDL_AudioSpec to{SDL_AUDIO_F32, static_cast<int>(channels), from.freq};
        if (SDL_SetAudioStreamFormat(music, nullptr, &from)) {
            out = SDL_CreateAudioStream(&to, &to);
        }
        if (out != nullptr && !SDL_SetAudioStreamGetCallback(out, give, this)) {
            SDL_DestroyAudioStream(std::exchange(out, nullptr));
        }
    }
    ~RearStream() { SDL_DestroyAudioStream(out); }  // waits until the sound thread is out of give()
    RearStream(const RearStream&) = delete;
    RearStream& operator=(const RearStream&) = delete;

    // The sound thread asks for so many bytes more. Where the music has none it gets silence: the rest that is still on
    // its way to the rear is heard.
    static void SDLCALL give(void* self, SDL_AudioStream* stream, int more, int /*in_all*/) {
        RearStream& r = *static_cast<RearStream*>(self);
        const std::size_t frame = r.channels * sizeof(float);
        std::size_t frames = more > 0 ? (static_cast<std::size_t>(more) + frame - 1) / frame : 0;
        while (frames > 0) {
            const std::size_t now = std::min(frames, r.stereo.size() / 2);
            const std::span<float> in = std::span{r.stereo}.first(now * 2);
            const int got = SDL_GetAudioStreamData(r.music, in.data(), static_cast<int>(in.size_bytes()));
            std::ranges::fill(in.subspan(static_cast<std::size_t>(std::max(got, 0)) / sizeof(float)), 0.0F);
            const std::span<float> samples = std::span{r.all}.first(now * r.channels);
            r.rear.process(in, samples, r.channels);
            if (!SDL_PutAudioStreamData(stream, samples.data(), static_cast<int>(samples.size_bytes()))) {
                return;
            }
            frames -= now;
        }
    }
};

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
    bool in_room = false;                          // with the echo of the room
    std::unique_ptr<SpatialMixer::Voice> echo{};   // that of a sound in the stream
    std::optional<audio::PcmFormat> echo_of{};     // it begins with the next samples
    SDL_AudioStream* stream = nullptr;
    bool music = false;
    std::unique_ptr<RearStream> rear{};  // stands on the device instead of the stream
    bool subsystem = false;
    int gain = 100;  // percent

    // What stands on the shared device.
    [[nodiscard]] SDL_AudioStream* on_device() const { return rear ? rear->out : stream; }
    [[nodiscard]] std::size_t rear_wanted() const {
        return music && shared && stream != nullptr ? shared->rear_channels() : 0;
    }
    // Music from behind, or not, as the speakers and the player want it now; only while nothing is on the device.
    void arrange() {
        const std::size_t channels = rear_wanted();
        if (channels == (rear ? rear->channels : 0)) {
            return;
        }
        rear.reset();
        if (channels > 0) {
            rear = std::make_unique<RearStream>(stream, channels);
            if (rear->out == nullptr) {
                OPENMOO2_LOG_WARN("platform", "no music from behind: {}", SDL_GetError());
                rear.reset();
            }
        }
    }
    // The same while it plays.
    void arrange_now() {
        if (stream == nullptr || rear_wanted() == (rear ? rear->channels : 0)) {
            return;
        }
        SDL_UnbindAudioStream(on_device());
        arrange();
        if (!SDL_BindAudioStream(shared->id, on_device())) {
            OPENMOO2_LOG_WARN("platform", "the music is not heard again: {}", SDL_GetError());
            close_stream();
        }
    }

    void apply_gain() const {
        if (place) {
            voice->set_volume(gain);
        }
        if (echo) {
            echo->set_volume(gain);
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
        if (echo) {
            echo->stop();
        }
        echo_of.reset();
        rear.reset();  // it asks the stream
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
            detail::give_back_sound();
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
            arrange();
        }
        if (stream == nullptr || !SDL_BindAudioStream(shared->id, on_device())) {
            OPENMOO2_LOG_WARN("platform", "no stream on the sound output ({} Hz, {} channels): {}", spec.freq,
                              spec.channels, SDL_GetError());
            close_stream();
            return false;
        }
        return true;
    }
    // The echo of a sound that plays in the stream: from the middle, through the library.
    void begin_echo(std::span<const std::uint8_t> samples) {
        const auto format = std::exchange(echo_of, std::nullopt);
        if (!format || !shared || shared->echo <= 0.0F || shared->room == audio::Room::none || !shared->open_placed()) {
            return;
        }
        if (!echo) {
            echo = shared->mixer->voice();
        }
        // Without it the sound itself goes on.
        static_cast<void>(echo->play_echo(audio::point_sound(samples, *format), format->rate, gain));
    }
    // All of the program; only the game's thread has streams (the main one before and after it runs).
    static std::vector<Impl*>& all() {
        static std::vector<Impl*> streams;
        return streams;
    }
};

void SoundOutput::choose(std::string name) const {
    device_->wanted = std::move(name);
}

void SoundOutput::listen(std::optional<audio::Listening> how) const {
    device_->places = how;
    look_at_speakers();
}

void SoundOutput::music_to_rear(std::optional<audio::Listening> how) const {
    device_->rear = how;
    look_at_speakers();
}

void SoundOutput::room(audio::Room room, float strength) const {
    device_->room = room;
    device_->echo = strength;
    look_at_speakers();
    if (device_->mixer && !device_->broken) {
        static_cast<void>(device_->mixer->enter(room, strength));  // without it no echo, everything else goes on
    }
}

bool SoundOutput::has_rooms() const {
    device_->load(audio::Listening::speakers);
    return device_->mixer && !device_->broken && device_->mixer->has_rooms();
}

void SoundOutput::front(float share) const {
    device_->share = share;
    if (device_->placed != nullptr && !SDL_SetAudioStreamGain(device_->placed, share / kHeadroom)) {
        OPENMOO2_LOG_WARN("platform", "SDL_SetAudioStreamGain({}) failed: {}", share, SDL_GetError());
    }
}

void SoundOutput::look_at_speakers() const {
    device_->fit_places();
    for (AudioStream::Impl* const one : AudioStream::Impl::all()) {
        if (one->shared != device_) {
            continue;
        }
        if (device_->broken && one->place) {
            one->close_stream();  // it would never end
        }
        one->arrange_now();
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
    if (device_->id == 0 || (device_->target() == device_->on && !device_->default_changed())) {
        return;
    }
    std::vector<AudioStream::Impl*> playing;
    for (AudioStream::Impl* const one : AudioStream::Impl::all()) {
        if (one->shared == device_ && one->stream != nullptr) {
            playing.push_back(one);
            SDL_UnbindAudioStream(one->on_device());
        }
    }
    SDL_UnbindAudioStream(device_->placed);
    SDL_CloseAudioDevice(device_->id);  // the limiter belongs to one device at a time
    device_->id = 0;
    const bool opened = device_->open();  // for its speakers, which can be more or fewer
    std::vector<SDL_AudioStream*> streams;
    if (device_->placed != nullptr) {
        streams.push_back(device_->placed);
    }
    for (AudioStream::Impl* const one : playing) {
        one->arrange();
        streams.push_back(one->on_device());
    }
    const int count = static_cast<int>(streams.size());
    if (opened && (count == 0 || SDL_BindAudioStreams(device_->id, streams.data(), count))) {
        look_at_speakers();  // ends the voices of a library that was given up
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

void AudioStream::is_music() {
    impl_->music = true;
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
    if (impl_->in_room) {
        impl_->echo_of = format;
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

void AudioStream::echo(bool on) {
    impl_->in_room = on;
}

void AudioStream::queue(std::span<const std::uint8_t> samples) {
    if (impl_->place) {
        std::vector<float> sound(samples.size() / sizeof(float));
        if (!sound.empty()) {
            std::memcpy(sound.data(), samples.data(), sound.size() * sizeof(float));
            if (!impl_->voice->play(sound, impl_->place->rate, impl_->place->at, impl_->gain, impl_->in_room)) {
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
    impl_->begin_echo(samples);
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
