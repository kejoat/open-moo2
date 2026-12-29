// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game's effects together with the library for sounds with a place (#1878): a fade makes no tick, and a library
// that refuses leaves the places we work out ourselves. Samples in memory or the silent driver: nothing is heard.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <numbers>
#include <span>
#include <thread>
#include <vector>

#include "../../src/app/src/game_sound.hpp"
#include "../formats/lbx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../platform/file_device.hpp"
#include "../platform/silent_device.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/audio_stream.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"

using namespace openmoo2;
using audio::Listening;
using platform::SpatialMixer;

namespace {

constexpr std::uint32_t kRate = 22050;
constexpr std::uint32_t kTone = 200;  // waves a second

// Effects of so many seconds: a loud, low tone.
content::DataFiles tones(std::uint32_t seconds = 1) {
    const std::filesystem::path dir = test::unique_root("openmoo2-sound-library");
    std::filesystem::create_directories(dir);
    const std::size_t count = std::size_t{kRate} * seconds;
    formats::Bytes wave = test::make_wav(1, kRate, 8, count);
    for (std::size_t i = 0; i < count; ++i) {
        const double at = 2.0 * std::numbers::pi * kTone * static_cast<double>(i) / kRate;
        wave[wave.size() - count + i] = static_cast<std::uint8_t>(std::lround(128.0 + 100.0 * std::sin(at)));
    }
    test::write_galaxy_file(dir / "SOUND.LBX", test::make_lbx(std::vector<formats::Bytes>(42, wave)));
    return content::DataFiles(dir);
}

// A sink straight on a voice of the mixer, without a device: the test asks for the samples itself.
class VoiceSink final : public audio::AudioSink {
public:
    explicit VoiceSink(SpatialMixer& mixer) : voice_(mixer.voice()) {}
    [[nodiscard]] bool open(const audio::PcmFormat&) override { return true; }
    [[nodiscard]] bool open_at(const audio::PcmFormat& format, const audio::EffectPlace& place) override {
        rate_ = format.rate;
        place_ = place;
        return true;
    }
    void queue(std::span<const std::uint8_t> bytes) override {
        std::vector<float> samples(bytes.size() / sizeof(float));
        std::memcpy(samples.data(), bytes.data(), samples.size() * sizeof(float));
        REQUIRE(voice_->play(samples, rate_, place_, 100));
    }
    [[nodiscard]] std::size_t queued_bytes() const override { return voice_->left() * sizeof(float); }
    [[nodiscard]] bool is_clock() const noexcept override { return true; }
    void close() override { voice_->stop(); }

private:
    std::unique_ptr<SpatialMixer::Voice> voice_;
    std::uint32_t rate_ = 0;
    audio::EffectPlace place_{};
};

// The largest step from one sample of a speaker to its next.
float steepest(std::span<const float> mix, std::size_t channels) {
    float most = 0.0F;
    for (std::size_t i = channels; i < mix.size(); ++i) {
        most = std::max(most, std::abs(mix[i] - mix[i - channels]));
    }
    return most;
}

}  // namespace

TEST_CASE("sound library: an effect that begins to fade or is stopped makes no tick (#1878)", "[app][audio]") {
    const std::filesystem::path file = platform::spatial_library_file(content::executable_dir());
    if (!std::filesystem::exists(file)) {
        SKIP("the library is not beside this program");
    }
    content::DataFiles files = tones();
    REQUIRE(files.error().empty());
    const std::uint8_t blast = audio::effect_entry(audio::Effect::explosion_large);  // also in the deep speaker (#1879)
    for (const Listening how :
         {Listening::speakers, Listening::headphones, Listening::surround_51, Listening::surround_71}) {
        const auto mixer = SpatialMixer::open(file, how);
        REQUIRE(mixer);
        app::GameSound out(&files, {.stream = [&mixer] { return std::make_unique<VoiceSink>(*mixer); }, .voices = 8},
                           100, 100);
        const auto next = [&mixer](std::size_t frames) {
            std::vector<float> mix(frames * mixer->channels());
            mixer->render(mix);
            return mix;
        };
        // One wave has 240 samples: the fade begins at twelve different points of it.
        for (std::size_t point = 0; point < 12; ++point) {
            for (const bool fade : {true, false}) {
                CAPTURE(static_cast<int>(how), point, fade);
                REQUIRE(out.play_effect_at(blast, 0, {.across = -40}));
                static_cast<void>(next(4800 + 20 * point));
                const float usual = steepest(next(480), mixer->channels());
                if (fade) {
                    out.fade_effect(blast);
                } else {
                    out.stop_effects();
                }
                const std::vector<float> after = next(480);
                CHECK(steepest(after, mixer->channels()) < 2.0F * usual);
                CHECK(std::ranges::max(after) > 0.02F);  // it goes on, falling
                out.stop_effects();
                static_cast<void>(next(4800));
            }
        }
    }
}

TEST_CASE("sound library: silent in the background, the echo that still rings, too (#1880)", "[app][audio]") {
    using namespace std::chrono_literals;
    if (!std::filesystem::exists(platform::spatial_library_file(content::executable_dir()))) {
        SKIP("the library is not beside this program");
    }
    const std::filesystem::path dir = test::unique_root("openmoo2-echo-away");
    std::filesystem::create_directories(dir);
    content::DataFiles files = tones(20);  // it still sounds when it is stopped, also on a busy machine
    REQUIRE(files.error().empty());
    for (const bool away : {false, true}) {
        CAPTURE(away);
        const std::filesystem::path file = dir / (away ? "away" : "here");
        SDL_AudioSpec spec{};
        std::size_t from = 0;  // the sample at which the sound has stopped, or at which all is silent
        {
            const test::FileDevice device(file);
            REQUIRE(device.there());
            app::GameSound out(&files, app::sound_of_player(false, false), 100, 100);
            out.set_rooms(1.0F);
            out.enter_room(audio::Room::hall);
            auto before = std::chrono::steady_clock::now();
            const auto run = [&](std::chrono::milliseconds time) {
                const auto end = std::chrono::steady_clock::now() + time;
                while (before < end) {
                    std::this_thread::sleep_for(5ms);
                    const auto now = std::chrono::steady_clock::now();
                    out.pass(std::chrono::duration_cast<std::chrono::microseconds>(now - before));
                    before = now;
                }
            };
            REQUIRE(out.play_effect(2, 0));
            REQUIRE(SDL_GetAudioDeviceFormat(0xFFFFFFFFU, &spec, nullptr));
            // The device writes more slowly on a busy machine (#2327), so the test waits for its samples and notes the
            // place in the file, not the time.
            const auto samples = [&] {
                std::error_code ec;
                const auto bytes = std::filesystem::file_size(file, ec);
                return ec ? std::size_t{0}
                          : static_cast<std::size_t>(bytes) /
                                (SDL_AUDIO_BITSIZE(static_cast<unsigned>(spec.format)) / 8U);
            };
            const auto tenths_more = [&](std::size_t tenths) {
                const std::size_t until = samples() + static_cast<std::size_t>(spec.freq) *
                                                          static_cast<std::size_t>(spec.channels) * tenths / 10;
                return test::wait_until([&] {
                    run(5ms);
                    return samples() >= until;
                });
            };
            REQUIRE(tenths_more(3));
            from = samples();
            out.stop_effects();
            out.set_away(away);
            if (away) {
                run(400ms);  // it is silent after a quarter of a second
                from = samples();
            }
            REQUIRE(tenths_more(7));
        }
        const std::vector<float> mix = test::samples_of(file, spec.format);
        const std::size_t second = static_cast<std::size_t>(spec.freq) * static_cast<std::size_t>(spec.channels);
        REQUIRE(mix.size() >= from + second * 7 / 10);
        CHECK(std::ranges::max(mix) > 0.3F);
        // A tenth of a second, half a second after the sound has stopped; in the background everything but the pieces
        // that were on their way.
        const auto rest = away ? std::span{mix}.subspan(from + second * 2 / 10)
                               : std::span{mix}.subspan(from + second * 5 / 10, second / 10);
        const float rings = std::abs(*std::ranges::max_element(rest, {}, [](float s) { return std::abs(s); }));
        INFO("still rings with " << rings);
        CHECK((rings > 0.0005F) != away);
        CHECK((!away || rings < 0.0001F));
    }
}

TEST_CASE("sound library: one that refuses is given up, and the next sound has our own two sides (#1878)",
          "[app][audio]") {
    const std::filesystem::path file = content::executable_dir() / OPENMOO2_REFUSING_LIBRARY;
    if (!std::filesystem::exists(file)) {
        SKIP("the stand-in is not beside this program");
    }
    const test::SilentDevice device;
    content::DataFiles files = tones(3);
    REQUIRE(files.error().empty());
    const audio::PcmFormat point{kRate, 1, audio::SampleKind::f32};
    const audio::EffectPlace left{.across = -70};
    for (const bool sound_refused : {true, false}) {
        CAPTURE(sound_refused);
        const platform::SoundOutput output(file);
        app::GameSound out(&files,
                           {.stream = [output] { return output.stream(); },
                            .voices = 8,
                            .listen = [output](std::optional<Listening> how) { output.listen(how); }},
                           100, 100);
        const auto probe = output.stream();
        out.listen(Listening::speakers);
        REQUIRE(probe->open_at(point, left));  // the stand-in is in use
        probe->close();
        REQUIRE(out.play_effect_at(2, 0, left));
        CHECK(out.effect_playing(2));
        if (sound_refused) {
            static_cast<void>(out.play_effect_at(3, 11025 - static_cast<int>(kRate), left));
            CHECK_FALSE(out.effect_playing(3));  // this one is lost
        } else {
            out.listen(Listening::headphones);
            CHECK_FALSE(out.effect_playing(2));  // the stand-in would play it for ever
        }
        CHECK_FALSE(probe->open_at(point, left));
        // Ours, on the way every other sound takes: it plays and it ends.
        REQUIRE(out.play_effect_at(4, 0, left));
        CHECK(out.effect_playing(4));
        CHECK(test::wait_until([&out] { return !out.effect_playing(4); }));
        out.listen(Listening::speakers);
        out.listen(Listening::headphones);
        CHECK_FALSE(probe->open_at(point, left));  // it stays so
    }
}
