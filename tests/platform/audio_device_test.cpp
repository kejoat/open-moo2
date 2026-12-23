// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The real audio device layer with SDL's dummy driver or muted; nothing is heard.
#include "openmoo2/platform/audio_device.hpp"

#include <catch2/catch_test_macros.hpp>

#include "../formats/text_builder.hpp"

using namespace openmoo2;

TEST_CASE("a muted request gives the silent device", "[platform][audio]") {
    const auto device = platform::open_audio_device({.muted = true});
    REQUIRE(device != nullptr);
    CHECK(device->muted());
}

TEST_CASE("the dummy driver device accepts a clip and stops it (no sound card involved)", "[platform][audio]") {
    // The test environment sets OPENMOO2_MUTE, which also gives the silent device: both paths must behave the same.
    const auto device = platform::open_audio_device({.muted = false, .dummy_driver = true});
    REQUIRE(device != nullptr);
    const auto wav = test::make_wav(1, 8000, 8, 800);
    const auto clip = audio::pcm_from_wav(wav);
    REQUIRE(clip.has_value());
    std::string error;
    CHECK(device->play(*clip, error));
    CHECK(error.empty());
    device->stop();
    CHECK_FALSE(device->playing());
}
