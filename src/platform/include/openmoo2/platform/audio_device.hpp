// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The sound card, behind audio::AudioDevice (SDL3 audio streams; no SDL types here). Independent of Platform (video):
// the device starts and stops the SDL audio subsystem itself.
//
//   auto device = platform::open_audio_device({.muted = options.mute});
//
// Safe by default for tests: `muted` (and OPENMOO2_MUTE=1 in the environment) gives the silent NullAudioDevice, and
// `dummy_driver` makes SDL use its dummy driver (the clip is "played" into nothing). A sound card that cannot be
// opened is no error: a warning is logged and the silent device is returned.
#include <memory>

#include "openmoo2/audio/audio.hpp"

namespace openmoo2::platform {

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct AudioOptions {
    bool muted = false;
    bool dummy_driver = false;
};
// NOLINTEND(readability-redundant-member-init)

[[nodiscard]] std::unique_ptr<audio::AudioDevice> open_audio_device(const AudioOptions& options);

// True when OPENMOO2_MUTE is set to anything but empty or "0".
[[nodiscard]] bool mute_requested_by_environment();

}  // namespace openmoo2::platform
