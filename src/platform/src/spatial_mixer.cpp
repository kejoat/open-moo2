// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/platform/spatial_mixer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "spatial_library.hpp"

namespace openmoo2::platform {
namespace {

// The library allows no source to be louder than 1, the listener may be: so every source is this much quieter.
constexpr float kListener = 4.0F;
// Its head data make a sound quieter than two speakers do, and deep tones much more than high ones (#2293). So
// everything gets louder, and what lies below about 80 Hz up to 3.4 times as much again, the same for both ears, so the
// direction stays. Found with whole battles (docs/design/sound.md).
constexpr float kHeadphones = 1.9F;
constexpr float kDeepLift = 2.4F;
constexpr float kDeepBelow = 80.0F;
// So that more speakers are together as loud as two: they were 3 dB quieter, measured the same way.
constexpr float kSurround = std::numbers::sqrt2_v<float>;
// A blast in the speaker for deep sounds: amplifiers play that channel 10 dB louder than all others.
constexpr float kDeepLoud = 0.5F;

// Where a source stands, on a circle around the listener.
struct Source {
    float degrees = 0.0F;
    float loud = 1.0F;
};

// The angle and the loudness that give exactly our own two sides (audio::gains_at) after the library has spread them.
// For two speakers it takes one and a half times the angle a and makes the sides (1 + sin a) / 2 + k cos a and
// (1 - sin a) / 2 + k cos a (its StereoConfig and ScaleAzimuthFront3_2).
Source between_speakers(const audio::EffectPlace& place) {
    constexpr float k = 0.0552305643F * std::numbers::sqrt3_v<float>;
    const audio::SideGains sides = audio::gains_at(place);
    const float both = sides.left + sides.right;
    const float ratio = (sides.right - sides.left) / both;
    float sine = ratio;
    for (int i = 0; i < 6; ++i) {  // converges at once, the ratio stays below 0.6
        sine = ratio * (1.0F + 2.0F * k * std::sqrt(1.0F - sine * sine));
    }
    return {.degrees = std::asin(sine) / 1.5F * 180.0F / std::numbers::pi_v<float>,
            .loud = both / (1.0F + 2.0F * k * std::sqrt(1.0F - sine * sine))};
}

// For the log.
const char* name_of(audio::Listening how) {
    switch (how) {
        case audio::Listening::headphones:
            return "headphones";
        case audio::Listening::surround_51:
            return "5.1 speakers";
        case audio::Listening::surround_71:
            return "7.1 speakers";
        case audio::Listening::speakers:
        case audio::Listening::by_device:
            break;
    }
    return "two speakers";
}

bool is_surround(audio::Listening how) {
    return audio::channels_of(how) > 2;
}

}  // namespace

struct SpatialMixer::Impl {
    const SpatialLibrary* al = nullptr;
    ALCdevice* device = nullptr;
    ALCcontext* context = nullptr;
    audio::Listening wanted = audio::Listening::speakers;
    bool around_head = false;  // the library does it, too
    int resampler = -1;        // the best it has; -1 = its default
    // The way to the speaker for deep sounds (#1879), and the filter that lets nothing go to the others.
    ALuint deep_effect = 0;
    ALuint deep_slot = 0;
    ALuint nothing = 0;
    // One echo for each room (#1880), made when it is first entered: a sound keeps the room in which it began, and an
    // echo that is changed while it rings would crack.
    struct Echo {
        ALuint effect = 0;
        ALuint slot = 0;
        float gain = 0.0F;
    };
    std::array<Echo, 4> echoes{};  // by audio::Room
    ALuint room_slot = 0;          // of the room that is entered; 0 = none
    std::array<float, 2> deep{};   // the deep tones at each ear, for lift_deep()

    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    ~Impl() {
        if (context != nullptr) {
            use();
            if (deep_slot != 0) {
                al->delete_slots(1, &deep_slot);
                al->delete_effects(1, &deep_effect);
            }
            for (const Echo& echo : echoes) {
                if (echo.slot != 0) {
                    al->delete_slots(1, &echo.slot);
                    al->delete_effects(1, &echo.effect);
                }
            }
            if (nothing != 0) {
                al->delete_filters(1, &nothing);
            }
            al->make_current(nullptr);
            al->destroy_context(context);
        }
        if (device != nullptr) {
            al->close_device(device);
        }
    }

    [[nodiscard]] const char* sounds_like() const {
        const bool no_head = wanted == audio::Listening::headphones && !around_head;
        return name_of(no_head ? audio::Listening::speakers : wanted);
    }

    // Every order goes to the context that was made current last.
    void use() const { al->make_current(context); }

    // Floating point for these ears or speakers, without the library's own limiter: ours comes after the sum of all.
    [[nodiscard]] static std::array<ALCint, 15> format(audio::Listening how) {
        const bool head = how == audio::Listening::headphones;
        const bool more = is_surround(how);
        return {ALC_FREQUENCY,
                static_cast<ALCint>(kRate),
                ALC_FORMAT_CHANNELS_SOFT,
                how == audio::Listening::surround_71   ? ALC_7POINT1_SOFT
                : how == audio::Listening::surround_51 ? ALC_5POINT1_SOFT
                                                       : ALC_STEREO_SOFT,
                ALC_FORMAT_TYPE_SOFT,
                ALC_FLOAT_SOFT,
                ALC_HRTF_SOFT,
                head ? ALC_TRUE : ALC_FALSE,
                ALC_OUTPUT_MODE_SOFT,
                head   ? ALC_STEREO_HRTF_SOFT
                : more ? ALC_ANY_SOFT
                       : ALC_STEREO_BASIC_SOFT,
                ALC_OUTPUT_LIMITER_SOFT,
                ALC_FALSE,
                ALC_MAX_AUXILIARY_SENDS,
                1,  // the room, or the speaker for deep sounds
                0};
    }
    // What the library made of it.
    void look(audio::Listening how) {
        wanted = how;
        ALCint head = ALC_FALSE;
        al->device_values(device, ALC_HRTF_SOFT, 1, &head);
        around_head = head != ALC_FALSE;
        if (how == audio::Listening::headphones && !around_head) {
            OPENMOO2_LOG_WARN("platform", "the sound library has no data of a head: sounds go from left to right only");
        }
        if (is_surround(how)) {
            deep = {};  // other speakers, another stream
        }
        if (is_surround(how) && deep_slot == 0) {
            find_deep();
        }
    }
    // With headphones: gives back the deep tones that the head data take away. With two speakers nothing is changed,
    // only what still rings from the headphones goes down (in a few milliseconds), so that a change does not crack.
    void lift_deep(std::span<float> out) noexcept {
        if (!around_head && deep == std::array<float, 2>{}) {
            return;
        }
        const float share = 1.0F - std::exp(-2.0F * std::numbers::pi_v<float> * kDeepBelow / static_cast<float>(kRate));
        for (std::size_t i = 0; i + 1 < out.size(); i += 2) {
            for (std::size_t ear = 0; ear < 2; ++ear) {
                float& sample = out[i + ear];
                deep[ear] += share * ((around_head ? sample : 0.0F) - deep[ear]);
                sample += kDeepLift * deep[ear];
            }
        }
        for (float& ear : deep) {
            ear = std::abs(ear) < 1e-9F ? 0.0F : ear;  // over; and no numbers so small that they take long
        }
    }
    // The way to the speaker for deep sounds. Without it blasts sound like everything else.
    void find_deep() {
        if (!has_effects() || al->has_extension(device, "ALC_EXT_DEDICATED") == ALC_FALSE || !find_nothing()) {
            OPENMOO2_LOG_INFO("platform", "the sound library has nothing for the speaker for deep sounds");
            return;
        }
        static_cast<void>(al->error());
        al->new_effects(1, &deep_effect);
        al->new_slots(1, &deep_slot);
        al->effect_int(deep_effect, AL_EFFECT_TYPE, AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT);
        al->slot_int(deep_slot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(deep_effect));
        if (const ALenum error = al->error(); error != AL_NO_ERROR) {
            OPENMOO2_LOG_WARN("platform", "no way to the speaker for deep sounds: error {:#x}", error);
            al->delete_slots(1, &deep_slot);
            al->delete_effects(1, &deep_effect);
            deep_slot = deep_effect = 0;
        }
    }
    [[nodiscard]] bool has_effects() const {
        return al->effects && al->has_extension(device, "ALC_EXT_EFX") != ALC_FALSE;
    }
    [[nodiscard]] bool find_nothing() {
        if (nothing == 0) {
            static_cast<void>(al->error());
            al->new_filters(1, &nothing);
            al->filter_int(nothing, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
            al->filter_float(nothing, AL_LOWPASS_GAIN, 0.0F);
        }
        return nothing != 0;
    }
    // The echo of this shape; its loudness alone can change later.
    [[nodiscard]] bool make_echo(Echo& echo, const audio::RoomShape& room) {
        if (!has_effects() || !find_nothing()) {
            return false;
        }
        static_cast<void>(al->error());
        al->new_effects(1, &echo.effect);
        al->new_slots(1, &echo.slot);
        al->effect_int(echo.effect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
        al->effect_float(echo.effect, AL_EAXREVERB_GAINHF, room.treble);
        al->effect_float(echo.effect, AL_EAXREVERB_GAINLF, room.bass);
        al->effect_float(echo.effect, AL_EAXREVERB_LFREFERENCE, room.bass_below);
        al->effect_float(echo.effect, AL_EAXREVERB_DECAY_TIME, room.decay);
        al->effect_float(echo.effect, AL_EAXREVERB_DECAY_HFRATIO, room.decay_treble);
        al->effect_float(echo.effect, AL_EAXREVERB_REFLECTIONS_GAIN, room.early);
        al->effect_float(echo.effect, AL_EAXREVERB_REFLECTIONS_DELAY, room.early_delay);
        al->effect_float(echo.effect, AL_EAXREVERB_LATE_REVERB_GAIN, room.late);
        al->effect_float(echo.effect, AL_EAXREVERB_LATE_REVERB_DELAY, room.late_delay);
        al->effect_float(echo.effect, AL_EAXREVERB_DENSITY, room.density);
        al->effect_float(echo.effect, AL_EAXREVERB_DIFFUSION, room.diffusion);
        return set_loudness(echo, room.gain);
    }
    bool set_loudness(Echo& echo, float gain) {
        al->effect_float(echo.effect, AL_EAXREVERB_GAIN, gain);
        al->slot_int(echo.slot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(echo.effect));
        echo.gain = gain;
        if (const ALenum error = al->error(); error != AL_NO_ERROR) {
            OPENMOO2_LOG_WARN("platform", "the sound library has no echo of rooms: error {:#x}", error);
            al->delete_slots(1, &echo.slot);
            al->delete_effects(1, &echo.effect);
            echo = {};
            return false;
        }
        return true;
    }
    void find_resampler() {
        const int count = al->value(AL_NUM_RESAMPLERS_SOFT);
        for (int i = 0; al->text_at != nullptr && i < count; ++i) {
            const char* const name = al->text_at(AL_RESAMPLER_NAME_SOFT, i);
            if (name != nullptr && std::string_view{name} == "23rd order Sinc") {
                resampler = i;
            }
        }
    }
};

SpatialMixer::SpatialMixer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
SpatialMixer::~SpatialMixer() = default;

std::unique_ptr<SpatialMixer> SpatialMixer::open(const std::filesystem::path& file, audio::Listening how) {
    auto impl = std::make_unique<Impl>();
    impl->al = load_spatial_library(file);
    if (impl->al == nullptr) {
        return nullptr;
    }
    const auto format = Impl::format(how);
    impl->device = impl->al->open_device(nullptr);
    if (impl->device != nullptr) {
        impl->context = impl->al->create_context(impl->device, format.data());
    }
    if (impl->context == nullptr || impl->al->make_current(impl->context) == ALC_FALSE) {
        OPENMOO2_LOG_WARN("platform",
                          "the sound library does not start: sounds have their place from left to right only");
        return nullptr;
    }
    impl->al->distance_model(AL_NONE);  // how loud a place is, we say
    impl->al->listener(AL_GAIN, kListener);
    impl->find_resampler();
    impl->look(how);
    const char* const version = impl->al->text(AL_VERSION);
    OPENMOO2_LOG_INFO("platform", "sounds with a place: {} ({}), {}", file.filename().string(),
                      version != nullptr ? version : "no version", impl->sounds_like());
    static_cast<void>(impl->al->error());
    return std::unique_ptr<SpatialMixer>(new SpatialMixer(std::move(impl)));
}

audio::Listening SpatialMixer::listening() const noexcept {
    return impl_->wanted;
}

std::size_t SpatialMixer::channels() const noexcept {
    return audio::channels_of(impl_->wanted);
}

bool SpatialMixer::has_rooms() const noexcept {
    return impl_->has_effects();
}

bool SpatialMixer::enter(audio::Room room, float strength) {
    impl_->use();
    impl_->room_slot = 0;
    const audio::RoomShape shape = audio::shape_of(room, strength);
    if (shape.gain <= 0.0F) {
        return true;  // what still rings dies away
    }
    Impl::Echo& echo = impl_->echoes.at(static_cast<std::size_t>(room));
    static_cast<void>(impl_->al->error());
    if (echo.slot == 0 ? !impl_->make_echo(echo, shape)
                       : echo.gain != shape.gain && !impl_->set_loudness(echo, shape.gain)) {
        return false;
    }
    impl_->room_slot = echo.slot;
    return true;
}

bool SpatialMixer::listen(audio::Listening how) {
    if (how == impl_->wanted) {
        return true;
    }
    impl_->use();
    const auto format = Impl::format(how);
    if (impl_->al->reset_device(impl_->device, format.data()) == ALC_FALSE) {
        OPENMOO2_LOG_WARN("platform", "the sound library does not change to {}", name_of(how));
        return false;
    }
    impl_->look(how);
    OPENMOO2_LOG_INFO("platform", "sounds with a place: now {}", impl_->sounds_like());
    return true;
}

void SpatialMixer::render(std::span<float> out) noexcept {
    impl_->al->render(impl_->device, out.data(), static_cast<ALCsizei>(out.size() / channels()));
    for (float& sample : out) {
        // From an exchanged library: one value that is no number would silence our limiter for good.
        sample = std::isfinite(sample) ? sample : 0.0F;
    }
    if (channels() == 2) {
        impl_->lift_deep(out);
    }
}

std::unique_ptr<SpatialMixer::Voice> SpatialMixer::voice() {
    return std::make_unique<Voice>(*impl_);
}

SpatialMixer::Voice::Voice(Impl& mixer) : mixer_(mixer) {
    mixer_.use();
    mixer_.al->new_sources(1, &source_);
    mixer_.al->new_buffers(1, &buffer_);
    mixer_.al->set_int(source_, AL_SOURCE_RELATIVE, AL_TRUE);
    if (mixer_.resampler >= 0) {
        mixer_.al->set_int(source_, AL_SOURCE_RESAMPLER_SOFT, mixer_.resampler);
    }
}

SpatialMixer::Voice::~Voice() {
    stop();
    mixer_.al->delete_sources(1, &source_);
    mixer_.al->delete_buffers(1, &buffer_);
    if (deep_source_ != 0) {
        mixer_.al->delete_sources(1, &deep_source_);
        mixer_.al->delete_buffers(1, &deep_buffer_);
    }
}

// The deep part of a blast, only for its own speaker.
void SpatialMixer::Voice::play_deep(std::span<const float> samples, std::uint32_t rate) {
    const SpatialLibrary& al = *mixer_.al;
    if (deep_source_ == 0) {
        al.new_sources(1, &deep_source_);
        al.new_buffers(1, &deep_buffer_);
        al.set_int(deep_source_, AL_SOURCE_RELATIVE, AL_TRUE);
        al.set_int(deep_source_, AL_DIRECT_FILTER, static_cast<ALint>(mixer_.nothing));
    }
    const std::vector<float> deep = audio::deep_part(samples, rate);
    al.give_samples(deep_buffer_, AL_FORMAT_MONO_FLOAT32, deep.data(),
                    static_cast<ALsizei>(deep.size() * sizeof(float)), static_cast<ALsizei>(rate));
    al.set_int(deep_source_, AL_BUFFER, static_cast<ALint>(deep_buffer_));
    al.set_three(deep_source_, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(mixer_.deep_slot), 0, AL_FILTER_NULL);
}

bool SpatialMixer::Voice::play(std::span<const float> samples, std::uint32_t rate, const audio::EffectPlace& place,
                               int percent, bool in_room) {
    return begin(samples, rate, place, percent, in_room, false);
}

bool SpatialMixer::Voice::play_echo(std::span<const float> samples, std::uint32_t rate, int percent) {
    // It can take the place of one that is just stopped: it comes up while that one goes down (64 samples of the mix).
    std::vector<float> soft(samples.begin(), samples.end());
    const std::size_t up = std::min<std::size_t>(rate / 750, soft.size());
    for (std::size_t n = 0; n < up; ++n) {
        soft[n] *= static_cast<float>(n) / static_cast<float>(up);
    }
    return begin(soft, rate, {}, percent, true, true);
}

bool SpatialMixer::Voice::begin(std::span<const float> samples, std::uint32_t rate, const audio::EffectPlace& place,
                                int percent, bool in_room, bool only_echo) {
    stop();
    const SpatialLibrary& al = *mixer_.al;
    static_cast<void>(al.error());
    al.give_samples(buffer_, AL_FORMAT_MONO_FLOAT32, samples.data(), static_cast<ALsizei>(samples.size_bytes()),
                    static_cast<ALsizei>(rate));
    al.set_int(source_, AL_BUFFER, static_cast<ALint>(buffer_));
    Source at = between_speakers(place);
    if (mixer_.around_head) {
        const audio::HeadPlace head = audio::head_place(place);
        at = {.degrees = head.degrees, .loud = head.loud * kHeadphones};
    } else if (is_surround(mixer_.wanted)) {
        const audio::HeadPlace ring = audio::ring_place(place);
        at = {.degrees = ring.degrees, .loud = ring.loud * kSurround};
    }
    if (mixer_.nothing != 0) {
        const ALuint slot = in_room ? mixer_.room_slot : 0;  // 0 = no room yet
        al.set_int(source_, AL_DIRECT_FILTER, only_echo ? static_cast<ALint>(mixer_.nothing) : AL_FILTER_NULL);
        al.set_three(source_, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(slot), 0, AL_FILTER_NULL);
    } else if (only_echo) {
        return true;  // no room, so nothing to hear
    }
    const bool deep = place.blast && is_surround(mixer_.wanted) && mixer_.deep_slot != 0;
    if (deep) {
        play_deep(samples, rate);
    }
    const float turn = at.degrees * std::numbers::pi_v<float> / 180.0F;
    al.set_point(source_, AL_POSITION, std::sin(turn), 0.0F, -std::cos(turn));
    loud_ = at.loud;
    deep_loud_ = audio::ring_place(place).loud * kDeepLoud;
    percent_ = percent;
    apply_volume();
    al.play(source_);
    if (deep) {
        al.play(deep_source_);
    }
    if (const ALenum error = al.error(); error != AL_NO_ERROR) {
        OPENMOO2_LOG_WARN("platform", "the sound library refuses a sound of {} samples, {} Hz: error {:#x}",
                          samples.size(), rate, error);
        stop();
        return false;
    }
    length_ = samples.size();
    return true;
}

std::size_t SpatialMixer::Voice::left() const {
    if (length_ == 0) {
        return 0;
    }
    mixer_.use();
    ALint state = AL_STOPPED;
    ALint at = 0;
    mixer_.al->get_int(source_, AL_SAMPLE_OFFSET, &at);
    mixer_.al->get_int(source_, AL_SOURCE_STATE, &state);
    if (state != AL_PLAYING) {
        return 0;
    }
    return length_ - std::min(length_ - 1, static_cast<std::size_t>(std::max(at, 0)));
}

void SpatialMixer::Voice::set_volume(int percent) {
    percent_ = percent;
    mixer_.use();
    apply_volume();
}

void SpatialMixer::Voice::apply_volume() const {
    const float share = static_cast<float>(std::clamp(percent_, 0, 100)) / 100.0F;
    mixer_.al->set_float(source_, AL_GAIN, std::min(loud_ * share / kListener, 1.0F));
    if (deep_source_ != 0) {
        mixer_.al->set_float(deep_source_, AL_GAIN, std::min(deep_loud_ * share / kListener, 1.0F));
    }
}

void SpatialMixer::Voice::stop() {
    mixer_.use();
    mixer_.al->stop(source_);
    mixer_.al->set_int(source_, AL_BUFFER, 0);
    if (deep_source_ != 0) {
        mixer_.al->stop(deep_source_);
        mixer_.al->set_int(deep_source_, AL_BUFFER, 0);
    }
    length_ = 0;
}

}  // namespace openmoo2::platform
