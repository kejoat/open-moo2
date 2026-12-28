// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The samples and the loudness of an own sound, and that every sound the game can ask for has a name (#1883). Made-up
// tones.
#include "openmoo2/audio/own_sound.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <memory>
#include <set>
#include <vector>

#include "../formats/wav_builder.hpp"
#include "openmoo2/audio/game_audio.hpp"

using namespace openmoo2;
using Catch::Approx;
using test::Tone;

namespace {

std::shared_ptr<const audio::OwnSound> own(const Tone& t, bool music = false) {
    const auto sound = audio::OwnSound::open(std::make_shared<formats::MemorySource>("test", test::wav(t)), music);
    REQUIRE(sound);
    return *sound;
}

}  // namespace

TEST_CASE("own sounds: every sound and every piece the game asks for has a name", "[audio][own]") {
    for (int e = 0; e <= static_cast<int>(audio::Effect::beam_back_at_shield); ++e) {
        const auto effect = static_cast<audio::Effect>(e);
        INFO(audio::effect_name(effect));
        CHECK(formats::sound_place_of_number(false, audio::effect_entry(effect)) != nullptr);
    }
    std::set<audio::TrackId> tracks;
    for (int c = 0; c <= static_cast<int>(audio::MusicCue::diplomacy); ++c) {
        for (int theme = 0; theme <= 16; ++theme) {
            for (unsigned pick = 0; pick < 3; ++pick) {
                if (const auto plan =
                        audio::plan_music(static_cast<audio::MusicCue>(c), theme, [pick](unsigned) { return pick; })) {
                    tracks.insert(plan->track);
                }
            }
        }
    }
    std::size_t music = 0;
    for (const formats::SoundPlace& p : formats::sound_places()) {
        music += p.music ? std::size_t{1} : std::size_t{0};
        CHECK((!p.music || tracks.contains(p.number)));  // and no name is for nothing
    }
    CHECK(tracks.size() == music);
}

TEST_CASE("own sounds: the samples come out as they are, in pieces of any size", "[audio][own]") {
    for (const std::uint16_t bits : {std::uint16_t{8}, std::uint16_t{16}}) {
        for (const std::uint16_t channels : {std::uint16_t{1}, std::uint16_t{2}}) {
            const Tone t{.channels = channels, .bits = bits};
            const auto sound = own(t);
            std::vector<float> all;
            for (std::uint64_t at = 0; at < sound->shape().frames();) {
                const auto n = std::min<std::uint64_t>(777, sound->shape().frames() - at);
                REQUIRE(sound->read(at, static_cast<std::size_t>(n), 1.0F, all));
                at += n;
            }
            REQUIRE(all.size() == sound->shape().frames() * channels);
            float worst = 0.0F;
            for (std::size_t i = 0; i < all.size(); ++i) {
                const double wave =
                    0.5 * std::sin(2.0 * 3.14159265358979 * 441.0 * static_cast<double>(i / channels) / 22050.0);
                worst = std::max(worst, std::abs(all[i] - static_cast<float>(wave)));
            }
            CHECK(worst < (bits == 8 ? 0.01F : 0.0001F));
        }
    }
    const auto sound = own({});
    std::vector<float> out{1.0F};
    CHECK_FALSE(sound->read(sound->shape().frames(), 1, 1.0F, out));
    CHECK_FALSE(sound->read(~std::uint64_t{0}, 2, 1.0F, out));
    CHECK(out.size() == 1);
    CHECK(sound->read(sound->shape().frames(), 0, 1.0F, out));
}

TEST_CASE("own sounds: loudness does not depend on form, length or pauses", "[audio][own]") {
    const double wanted = 0.5 / std::sqrt(2.0);
    CHECK(own({})->loudness() == Approx(wanted).epsilon(0.02));
    CHECK(own({.rate = 48000, .channels = 2})->loudness() == Approx(wanted).epsilon(0.02));
    CHECK(own({.bits = 8})->loudness() == Approx(wanted).epsilon(0.02));
    CHECK(own({.rate = 8000, .bits = 8, .seconds = 300.0}, true)->loudness() == Approx(wanted).epsilon(0.02));
    // Half of it is silence.
    std::vector<std::uint8_t> samples = test::tone_samples({.bits = 8, .seconds = 1.0});
    samples.resize(samples.size() * 2, 128);
    CHECK(audio::loudness_u8(samples, 1, 22050) == Approx(wanted).epsilon(0.02));
    CHECK(audio::loudness_u8({}, 1, 22050) == 0.0);
    CHECK(audio::loudness_u8(std::vector<std::uint8_t>(5000, 128), 1, 22050) == 0.0);
}

TEST_CASE("own sounds: as loud as the sound they replace, and no loud surprise", "[audio][own]") {
    CHECK(audio::gain_for(0.4, 0.1) == Approx(0.25));
    CHECK(audio::gain_for(0.1, 0.15) == Approx(1.5));
    CHECK(audio::gain_for(0.01, 0.4) == Approx(2.0));  // its noise would grow, too
    CHECK(audio::gain_for(0.0, 0.4) == Approx(0.4));   // silence, and no surprise if there is more in it
    CHECK(audio::gain_for(0.7, 0.0) < 0.2F);           // nothing to compare with
}

TEST_CASE("own sounds: a sound is measured whole, in steps, and one that is known not again", "[audio][own]") {
    const auto sound = own({.rate = 48000, .channels = 2, .seconds = 20.0}, true);
    CHECK(sound->state() == audio::OwnSound::State::more);
    int steps = 0;
    while (sound->prepare(std::chrono::microseconds{0}) == audio::OwnSound::State::more) {
        ++steps;
    }
    CHECK(steps > 100);
    const double loud = sound->loudness();
    CHECK(loud == own({.rate = 48000, .channels = 2, .seconds = 20.0}, true)->loudness());
    const auto known = own({.rate = 48000, .channels = 2, .seconds = 20.0}, true);
    known->take_loudness(0.25);
    CHECK(known->state() == audio::OwnSound::State::ready);
    CHECK(known->loudness() == 0.25);
}
