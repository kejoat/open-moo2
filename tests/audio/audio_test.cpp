// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading WAV data and the silent audio device, with made-up entries (text_builder.hpp). No player data, no sound card.
#include "openmoo2/audio/audio.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>

#include "../formats/text_builder.hpp"

using namespace openmoo2;

TEST_CASE("pcm_from_wav finds the format and the samples", "[audio]") {
    const auto wav = test::make_wav(1, 1000, 8, 2000);
    const auto clip = audio::pcm_from_wav(wav, "SOUND.LBX:1");
    REQUIRE(clip.has_value());
    CHECK(clip->rate == 1000);
    CHECK(clip->channels == 1);
    CHECK(clip->bits == 8);
    CHECK(clip->data.size() == 2000);
    CHECK(clip->data[0] == 0x80);
    CHECK(clip->seconds() == 2.0);
    const auto stereo = test::make_wav(2, 1000, 16, 4000);
    const auto c2 = audio::pcm_from_wav(stereo);
    REQUIRE(c2.has_value());
    CHECK(c2->frame_bytes() == 4);
    CHECK(c2->seconds() == 1.0);
}

TEST_CASE("pcm_from_wav keeps chunks after the data out of the samples and names the values of a bad format",
          "[audio]") {
    const auto wav = test::make_wav(1, 8000, 8, 100, test::bytes_of("LIST\x04\0\0\0abcd"));
    const auto clip = audio::pcm_from_wav(wav);
    REQUIRE(clip.has_value());
    CHECK(clip->data.size() == 100);
    const auto odd = audio::pcm_from_wav(test::make_wav(1, 8000, 12, 10), "X.LBX:3");
    REQUIRE_FALSE(odd.has_value());
    CHECK(odd.error().find("X.LBX:3") != std::string::npos);
    CHECK(odd.error().find("12 bits") != std::string::npos);
    CHECK_FALSE(audio::pcm_from_wav(test::bytes_of("not a wav at all")).has_value());
}

TEST_CASE("the silent device follows the length of the clip and plays nothing", "[audio]") {
    const auto wav = test::make_wav(1, 1000, 8, 2000);
    const auto clip = audio::pcm_from_wav(wav);
    audio::NullAudioDevice dev;
    CHECK(dev.muted());
    CHECK_FALSE(dev.playing());
    std::string error;
    REQUIRE(dev.play(*clip, error));
    CHECK(dev.playing());
    dev.advance(1500);
    CHECK(dev.playing());
    dev.advance(600);
    CHECK_FALSE(dev.playing());
    CHECK(dev.clips_started() == 1);
    REQUIRE(dev.play(*clip, error));
    dev.stop();
    CHECK_FALSE(dev.playing());
    CHECK(dev.clips_started() == 2);
}

TEST_CASE("pcm_from_wav gives whole samples only: a stray last byte does not silence a stereo clip (#1915)",
          "[audio]") {
    for (const auto& [channels, bits, bytes, whole] :
         {std::array<std::uint16_t, 4>{2, 8, 5, 4}, {1, 8, 5, 5}, {2, 16, 11, 8}, {1, 16, 5, 4}, {2, 8, 1, 0}}) {
        CAPTURE(channels, bits, bytes);
        const auto wav = test::make_wav(channels, 22050, bits, bytes);
        const auto clip = audio::pcm_from_wav(wav);
        REQUIRE(clip.has_value());
        CHECK(clip->data.size() == whole);
    }
}
