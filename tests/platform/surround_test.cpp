// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// 5.1 and 7.1 speakers (#1879): which speaker gets what, as samples in memory or in a file. Nothing is heard.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "file_device.hpp"
#include "openmoo2/audio/placed_sound.hpp"
#include "openmoo2/audio/rear_music.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/audio_stream.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"
#include "silent_device.hpp"

using namespace openmoo2;
using audio::EffectPlace;
using audio::Listening;
using platform::SpatialMixer;

namespace {

// The order of the channels.
constexpr std::size_t kFrontLeft = 0;
constexpr std::size_t kFrontRight = 1;
constexpr std::size_t kMiddle = 2;
constexpr std::size_t kDeep = 3;
constexpr std::size_t kBackLeft = 4;
constexpr std::size_t kBackRight = 5;
constexpr std::size_t kSideLeft = 6;
constexpr std::size_t kSideRight = 7;

std::filesystem::path library() {
    return platform::spatial_library_file(content::executable_dir());
}

std::unique_ptr<SpatialMixer> mixer_or_skip(Listening how) {
    if (!std::filesystem::exists(library())) {
        SKIP("the library is not beside this program");
    }
    auto mixer = SpatialMixer::open(library(), how);
    REQUIRE(mixer);
    return mixer;
}

std::vector<float> noise(std::size_t samples) {
    std::minstd_rand random(7);
    std::vector<float> out(samples);
    for (float& s : out) {
        s = 0.25F * (static_cast<float>(random() % 2001U) / 1000.0F - 1.0F);
    }
    return out;
}

std::vector<float> tone(double pitch, double seconds, std::uint32_t rate = SpatialMixer::kRate, float loud = 0.25F) {
    std::vector<float> out(static_cast<std::size_t>(rate * seconds));
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = loud * static_cast<float>(std::sin(2.0 * std::numbers::pi * pitch * static_cast<double>(i) / rate));
    }
    return out;
}

std::vector<float> rendered(SpatialMixer& mixer, std::size_t frames) {
    std::vector<float> out(frames * mixer.channels());
    for (std::size_t at = 0; at < frames; at += 480) {
        mixer.render(
            std::span{out}.subspan(at * mixer.channels(), std::min<std::size_t>(480, frames - at) * mixer.channels()));
    }
    return out;
}

// The mean strength of each speaker.
std::array<double, 8> strength(std::span<const float> mix, std::size_t channels) {
    std::array<double, 8> out{};
    for (std::size_t i = 0; i < mix.size(); ++i) {
        out.at(i % channels) += double{mix[i]} * mix[i];
    }
    for (double& s : out) {
        s = std::sqrt(s * static_cast<double>(channels) / static_cast<double>(mix.size()));
    }
    return out;
}

double together(const std::array<double, 8>& each) {
    double sum = 0.0;
    for (const double s : each) {
        sum += s * s;
    }
    return std::sqrt(sum);
}

double decibels(double ratio) {
    return 20.0 * std::log10(ratio);
}

std::array<double, 8> heard_from(SpatialMixer& mixer, const std::vector<float>& sound, const EffectPlace& place) {
    const auto voice = mixer.voice();
    REQUIRE(voice->play(sound, SpatialMixer::kRate, place, 100));
    static_cast<void>(rendered(mixer, 4800));
    return strength(rendered(mixer, 24000), mixer.channels());
}

}  // namespace

TEST_CASE("surround: the device decides how many speakers a wish gets (#1879)", "[audio]") {
    using enum Listening;
    for (const int channels : {0, 1, 2, 4, 5, 6, 7, 8, 12}) {
        CAPTURE(channels);
        CHECK(audio::listening_on(speakers, channels) == speakers);
        CHECK(audio::listening_on(headphones, channels) == headphones);
        const Listening most = channels >= 8 ? surround_71 : channels >= 6 ? surround_51 : speakers;
        CHECK(audio::listening_on(by_device, channels) == most);
        CHECK(audio::listening_on(surround_71, channels) == most);
        CHECK(audio::listening_on(surround_51, channels) == (channels >= 6 ? surround_51 : speakers));
    }
    CHECK(audio::channels_of(speakers) == 2);
    CHECK(audio::channels_of(headphones) == 2);
    CHECK(audio::channels_of(surround_51) == 6);
    CHECK(audio::channels_of(surround_71) == 8);
    // Blasts, and nothing else of what the music steps back for.
    CHECK(audio::is_blast(audio::effect_entry(audio::Effect::explosion_large)));
    CHECK(audio::is_blast(audio::effect_entry(audio::Effect::monster_62)));
    CHECK_FALSE(audio::is_blast(audio::effect_entry(audio::Effect::new_turn)));
    CHECK_FALSE(audio::is_blast(audio::effect_entry(audio::Effect::boarding)));
    CHECK_FALSE(audio::is_blast(audio::effect_entry(audio::Effect::beam_2)));
}

TEST_CASE("surround: the picture lies in front, what is beyond it beside the player (#1879)", "[platform][audio]") {
    const std::vector<float> sound = noise(48000);
    const auto two = mixer_or_skip(Listening::speakers);
    for (const Listening how : {Listening::surround_51, Listening::surround_71}) {
        const auto mixer = mixer_or_skip(how);
        const bool seven = how == Listening::surround_71;
        CAPTURE(seven);
        REQUIRE(mixer->channels() == (seven ? 8 : 6));
        const std::size_t beside = seven ? kSideLeft : kBackLeft;
        const auto ahead = heard_from(*mixer, sound, {});
        CHECK(std::abs(ahead[kFrontLeft] / ahead[kFrontRight] - 1.0) < 0.02);
        CHECK(ahead[kFrontLeft] > 2.5 * ahead[kBackLeft]);
        const auto left = heard_from(*mixer, sound, {.across = -100});
        const auto right = heard_from(*mixer, sound, {.across = 100});
        CHECK(std::abs(left[kFrontLeft] / right[kFrontRight] - 1.0) < 0.02);
        CHECK(std::abs(left[beside] / right[beside + 1] - 1.0) < 0.05);
        CHECK(left[kFrontLeft] == std::ranges::max(left));
        CHECK(left[kFrontLeft] > 2.0 * left[kFrontRight]);
        const auto far = heard_from(*mixer, sound, {.across = -600, .away = 500});
        CHECK(far[beside] == std::ranges::max(far));
        CHECK(far[beside] > 2.0 * far[kFrontRight]);
        // Nothing but blasts comes from the speaker for deep sounds.
        CHECK(ahead[kDeep] + left[kDeep] + far[kDeep] < 1e-6);
        for (const EffectPlace place : {EffectPlace{}, EffectPlace{.across = 50}, EffectPlace{.across = -100},
                                        EffectPlace{.across = 250, .away = 150}}) {
            const double here = together(heard_from(*mixer, sound, place));
            const double there = together(heard_from(*two, sound, place));
            INFO("across " << place.across << ": louder than two speakers by " << decibels(here / there) << " dB");
            CHECK(std::abs(decibels(here / there)) < 1.5);
        }
    }
}

TEST_CASE("surround: the deep part of a blast has its own speaker, and no other changes (#1879)", "[platform][audio]") {
    const std::vector<float> low = audio::deep_part(tone(50.0, 1.0), 48000);
    CHECK(low.size() == 48000);
    CHECK(together(strength(std::span{low}.last(24000), 1)) > 0.9 * 0.25 / std::numbers::sqrt2);
    const std::vector<float> high = audio::deep_part(tone(440.0, 1.0), 48000);
    CHECK(together(strength(std::span{high}.last(24000), 1)) < 0.001);
    CHECK(audio::deep_part(tone(50.0, 1.0, 200), 200) == tone(50.0, 1.0, 200));
    for (const Listening how : {Listening::surround_51, Listening::surround_71}) {
        const auto mixer = mixer_or_skip(how);
        const EffectPlace place{.across = -60};
        const EffectPlace blast{.across = -60, .blast = true};
        const std::vector<float> rumble = tone(50.0, 1.0);
        const auto plain = heard_from(*mixer, rumble, place);
        const auto deep = heard_from(*mixer, rumble, blast);
        CHECK(plain[kDeep] < 1e-6);
        INFO("deep " << deep[kDeep] << ", front left " << deep[kFrontLeft]);
        CHECK(deep[kDeep] / (0.25 / std::numbers::sqrt2) > 0.4);
        CHECK(deep[kDeep] / (0.25 / std::numbers::sqrt2) < 0.6);
        for (std::size_t c = 0; c < mixer->channels(); ++c) {
            if (c != kDeep) {
                CHECK(std::abs(deep.at(c) - plain.at(c)) < 0.001);
            }
        }
        CHECK(heard_from(*mixer, tone(1000.0, 1.0), blast)[kDeep] < 0.001);
        // Its volume and its end are those of the sound.
        const auto voice = mixer->voice();
        REQUIRE(voice->play(rumble, SpatialMixer::kRate, blast, 100));
        static_cast<void>(rendered(*mixer, 4800));
        voice->set_volume(50);
        static_cast<void>(rendered(*mixer, 960));
        CHECK(std::abs(strength(rendered(*mixer, 9600), mixer->channels())[kDeep] / deep[kDeep] - 0.5) < 0.03);
        voice->stop();
        static_cast<void>(rendered(*mixer, 480));
        CHECK(together(strength(rendered(*mixer, 4800), mixer->channels())) < 1e-6);
        REQUIRE(voice->play(rumble, SpatialMixer::kRate, place, 100));  // the next one is none
        static_cast<void>(rendered(*mixer, 4800));
        CHECK(strength(rendered(*mixer, 9600), mixer->channels())[kDeep] < 1e-6);
    }
}

TEST_CASE("surround: another number of speakers while blasts sound, and nothing cracks (#1879)", "[platform][audio]") {
    const auto mixer = mixer_or_skip(Listening::speakers);
    const auto voice = mixer->voice();
    const auto blast = mixer->voice();
    REQUIRE(voice->play(tone(200.0, 5.0), SpatialMixer::kRate, {.across = -40}, 100));
    for (const Listening how : {Listening::surround_51, Listening::surround_71, Listening::headphones,
                                Listening::surround_71, Listening::speakers, Listening::surround_51}) {
        CAPTURE(static_cast<int>(how));
        const std::size_t left = voice->left();
        REQUIRE(mixer->listen(how));
        CHECK(voice->left() == left);
        const std::size_t channels = mixer->channels();
        CHECK(channels == audio::channels_of(how));
        REQUIRE(blast->play(tone(50.0, 3.0), SpatialMixer::kRate, {.across = 30, .blast = true}, 100));
        static_cast<void>(rendered(*mixer, 960));
        const std::vector<float> mix = rendered(*mixer, 4800);
        for (std::size_t c = 0; c < channels; ++c) {
            float most = 0.0F;
            for (std::size_t i = c + channels; i < mix.size(); i += channels) {
                most = std::max(most, std::abs(mix[i] - mix[i - channels]));
            }
            CAPTURE(c);
            CHECK(most < 0.03F);  // the tone alone has 0.0065
        }
        const auto each = strength(mix, channels);
        CHECK(each[kFrontLeft] > 0.02);
        CHECK((channels == 2 || each[kDeep] > 0.05));
    }
}

TEST_CASE("surround: music from behind is soft and late, in front it stays as it is (#1879)", "[audio]") {
    for (const std::size_t channels : {std::size_t{6}, std::size_t{8}}) {
        CAPTURE(channels);
        audio::RearMusic music;
        std::vector<float> in(9600);
        for (std::size_t i = 0; i < in.size(); i += 2) {
            in[i] = i < 4800 ? 0.5F : 0.0F;  // left only, and then nothing
        }
        std::vector<float> out(in.size() / 2 * channels, 9.0F);
        for (std::size_t at = 0; at < 4800; at += 300) {  // in pieces
            music.process(std::span{in}.subspan(at * 2, 600), std::span{out}.subspan(at * channels, 300 * channels),
                          channels);
        }
        const auto sample = [&](std::size_t frame, std::size_t channel) { return out[frame * channels + channel]; };
        for (std::size_t f = 0; f < 4800; ++f) {
            const bool same = sample(f, kFrontLeft) == in[2 * f] && sample(f, kFrontRight) == 0.0F &&
                              sample(f, kMiddle) == 0.0F && sample(f, kDeep) == 0.0F && sample(f, kBackRight) == 0.0F;
            if (!same) {
                FAIL("frame " << f);
            }
        }
        CHECK(sample(audio::RearMusic::kLater - 1, kBackLeft) == 0.0F);
        CHECK(sample(audio::RearMusic::kLater, kBackLeft) > 0.0F);
        const float behind = sample(2000, kBackLeft);
        const float beside = channels == 8 ? sample(2000, kSideLeft) : 0.0F;
        CHECK(std::abs(std::sqrt(behind * behind + beside * beside) - 0.2F) < 0.001F);  // 8 dB below the front
        CHECK(sample(2400 + audio::RearMusic::kLater - 1, kBackLeft) > 0.1F);           // it is late at the end, too
        CHECK(std::abs(sample(4700, kBackLeft)) < 1e-6F);
        if (channels == 8) {
            CHECK(sample(2000, kSideRight) == 0.0F);
        }
    }
    audio::RearMusic music;
    std::vector<float> in(4, 1.0F);
    std::vector<float> two(4, 1.0F);
    music.process(in, two, 2);  // never asked for
    CHECK(two == std::vector<float>(4, 0.0F));
}

TEST_CASE("surround: what a card with 6 and 8 channels gets, and one with two (#1879)", "[platform][audio]") {
    if (!std::filesystem::exists(library())) {
        SKIP("the library is not beside this program");
    }
    const std::filesystem::path dir = test::unique_root("openmoo2-surround");
    std::filesystem::create_directories(dir);
    const std::vector<float> sound = tone(441.0, 0.5, 22050, 0.1F);
    const std::span<const std::uint8_t> bytes{reinterpret_cast<const std::uint8_t*>(sound.data()),
                                              sound.size() * sizeof(float)};
    int number = 0;
    enum class What : std::uint8_t { place, music, film };
    // What each channel of the card gets of half a second.
    const auto card = [&](int channels, Listening wish, What what) {
        const std::filesystem::path file = dir / std::to_string(++number);
        SDL_AudioSpec spec{};
        {
            const test::FileDevice device(file, channels);
            REQUIRE(device.there());
            CHECK(platform::sound_channels({}) == channels);
            CHECK(platform::sound_channels("no such device") == channels);
            const platform::SoundOutput output(library());
            output.listen(wish);
            output.music_to_rear(wish);
            const auto stream = what == What::music ? output.music_stream() : output.stream();
            if (what == What::place) {
                REQUIRE(stream->open_at({22050, 1, audio::SampleKind::f32}, {.across = 400, .away = 300}));
            } else {
                REQUIRE(stream->open({22050, 1, audio::SampleKind::f32}));
            }
            stream->queue(bytes);
            CHECK(test::wait_until([&] { return stream->queued_bytes() == 0; }));
            REQUIRE(SDL_GetAudioDeviceFormat(0xFFFFFFFFU, &spec, nullptr));
        }
        REQUIRE(spec.channels == channels);
        const std::vector<float> mix = test::samples_of(file, spec.format);
        REQUIRE(mix.size() > 10000);
        std::array<float, 8> top{};
        for (std::size_t i = 0; i < mix.size(); ++i) {
            float& most = top.at(i % static_cast<std::size_t>(channels));
            most = std::max(most, std::abs(mix[i]));
        }
        return top;
    };
    for (const int channels : {6, 8}) {
        CAPTURE(channels);
        const std::size_t beside = channels == 8 ? kSideRight : kBackRight;
        auto got = card(channels, Listening::by_device, What::place);
        CHECK(got[beside] == std::ranges::max(got));
        got = card(channels, Listening::speakers, What::place);  // the player's choice goes before
        CHECK(got[kFrontRight] > 0.02F);
        CHECK(got[kBackLeft] + got[kBackRight] + got[kMiddle] + got[kDeep] == 0.0F);
        got = card(channels, Listening::by_device, What::music);
        CHECK(std::abs(got[kFrontLeft] - 0.1F) < 0.003F);
        CHECK(std::abs(got[kFrontRight] - 0.1F) < 0.003F);
        CHECK(got[kMiddle] + got[kDeep] == 0.0F);
        CHECK(std::abs(got[kBackLeft] - (channels == 8 ? 0.028F : 0.04F)) < 0.003F);
        for (const auto& [wish, what] : {std::pair{Listening::speakers, What::music},
                                         {Listening::headphones, What::music},
                                         {Listening::by_device, What::film}}) {
            got = card(channels, wish, what);
            CHECK(std::abs(got[kFrontLeft] - 0.1F) < 0.003F);
            CHECK(got[kMiddle] + got[kDeep] + got[kBackLeft] + got[kBackRight] + got[kSideLeft] == 0.0F);
        }
    }
    const auto asked = card(2, Listening::surround_71, What::place);  // it has no more
    const auto today = card(2, Listening::speakers, What::place);
    CHECK(asked == today);
    CHECK(card(2, Listening::surround_71, What::music)[kFrontLeft] > 0.097F);
}

TEST_CASE("surround: the speakers change while music and a blast sound (#1879)", "[platform][audio]") {
    if (!std::filesystem::exists(library())) {
        SKIP("the library is not beside this program");
    }
    const test::SilentDevice device;
    const std::vector<std::string> names = platform::sound_devices();
    REQUIRE_FALSE(names.empty());
    const SDL_AudioSpec eight{SDL_AUDIO_F32, 8, 48000};
    SDL_AudioDeviceID held = SDL_OpenAudioDevice(0xFFFFFFFFU, &eight);
    REQUIRE(held != 0);
    const platform::SoundOutput output(library());
    const auto music = output.music_stream();
    const auto blast = output.stream();
    output.listen(Listening::by_device);
    output.music_to_rear(Listening::by_device);
    REQUIRE(music->open({22050, 2}));
    music->queue(std::vector<std::uint8_t>(std::size_t{22050} * 2 * 120, 0x90));
    const std::vector<float> long_one = noise(22050 * 120);  // for a busy machine (#2435)
    REQUIRE(blast->open_at({22050, 1, audio::SampleKind::f32}, {.across = -80, .blast = true}));
    blast->queue({reinterpret_cast<const std::uint8_t*>(long_one.data()), long_one.size() * sizeof(float)});
    const auto both_go_on = [&] {
        const std::size_t a = music->queued_bytes();
        const std::size_t b = blast->queued_bytes();
        CHECK(a > std::size_t{22050} * 2 * 10);
        CHECK(b > long_one.size() * sizeof(float) / 2);
        return test::wait_until([&] { return music->queued_bytes() < a && blast->queued_bytes() < b; });
    };
    CHECK(both_go_on());
    for (const auto wish : {std::optional{Listening::surround_51}, std::optional{Listening::headphones},
                            std::optional<Listening>{}, std::optional{Listening::surround_71},
                            std::optional{Listening::speakers}, std::optional{Listening::by_device}}) {
        output.listen(wish);
        output.music_to_rear(wish);
        CHECK(music->set_gain(70));
        CHECK(both_go_on());
    }
    // Another device, also one with two speakers.
    output.choose(names.front());
    output.move();
    CHECK(both_go_on());
    output.look_at_speakers();
    CHECK(both_go_on());
    SDL_CloseAudioDevice(held);
    platform::drop_sound_connection();
    CHECK(music->queued_bytes() + blast->queued_bytes() == 0);
    REQUIRE(music->open({22050, 2}));
    music->queue(std::vector<std::uint8_t>(std::size_t{22050} * 2 * 120, 0x90));
    REQUIRE(blast->open_at({22050, 1, audio::SampleKind::f32}, {.across = -80, .blast = true}));
    blast->queue({reinterpret_cast<const std::uint8_t*>(long_one.data()), long_one.size() * sizeof(float)});
    CHECK(platform::sound_channels({}) == 2);
    CHECK(both_go_on());
    // A short piece of music ends.
    REQUIRE(music->open({22050, 1}));
    music->queue(std::vector<std::uint8_t>(2205, 0x80));
    CHECK(test::wait_until([&] { return music->queued_bytes() == 0; }));
}

TEST_CASE("surround: another default device is opened anew, for its own number of speakers (#1879)",
          "[platform][audio]") {
    const test::SilentDevice device;
    const SDL_AudioSpec eight{SDL_AUDIO_F32, 8, 48000};
    const SDL_AudioDeviceID held = SDL_OpenAudioDevice(0xFFFFFFFFU, &eight);
    REQUIRE(held != 0);
    std::string name = "receiver";  // who the default is; nobody can plug in a device here
    const platform::SoundOutput output({}, [&name] { return name; });
    output.music_to_rear(Listening::by_device);
    const auto music = output.music_stream();
    REQUIRE(music->open({22050, 2}));
    music->queue(std::vector<std::uint8_t>(std::size_t{22050} * 2 * 120, 0x90));
    SDL_CloseAudioDevice(held);
    CHECK(platform::sound_channels({}) == 8);  // as long as it is open it says what it was asked for
    output.move();
    CHECK(platform::sound_channels({}) == 8);  // the same default: nothing is opened
    name = "headset";
    output.move();
    CHECK(platform::sound_channels({}) == 2);
    CHECK(music->is_clock());
    const std::size_t before = music->queued_bytes();
    CHECK(before > std::size_t{22050} * 2 * 10);
    CHECK(test::wait_until([&] { return music->queued_bytes() < before; }));  // it goes on
}

TEST_CASE("surround: the time of one call with 32 blasts", "[.measure-spatial]") {
    using Clock = std::chrono::steady_clock;
    const std::vector<float> sound = noise(std::size_t{22050} * 60);
    std::string said;
    const auto mixer = mixer_or_skip(Listening::surround_51);
    for (const Listening how : {Listening::surround_51, Listening::surround_71}) {
        REQUIRE(mixer->listen(how));
        for (const int count : {0, 1, 32}) {
            std::vector<std::unique_ptr<SpatialMixer::Voice>> voices;
            for (int i = 0; i < count; ++i) {
                voices.push_back(mixer->voice());
                REQUIRE(voices.back()->play(sound, 22050, {.across = 12 * i - 190, .blast = true}, 100));
            }
            std::vector<double> times;
            std::vector<float> out(480 * mixer->channels());
            for (int i = 0; i < 2000; ++i) {
                const auto begin = Clock::now();
                mixer->render(out);
                times.push_back(static_cast<double>(std::chrono::nanoseconds(Clock::now() - begin).count()) / 1000.0);
            }
            std::ranges::sort(times);
            said += std::format("\n{} channels, {} blasts, 10 ms: middle {:.1f} us, 99 of 100 below {:.1f} us",
                                mixer->channels(), count, times[1000], times[1980]);
        }
    }
    WARN(said);
}
