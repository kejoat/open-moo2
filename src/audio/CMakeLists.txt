# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# audio: sound and music logic (no SDL; the device is platform's job): PCM clips taken from WAV entries and the
# AudioDevice interface with a silent implementation (issue #69). The real device lives in platform.
openmoo2_add_module(audio SOURCES src/audio.cpp src/clean_sound.cpp src/game_audio.cpp src/limiter.cpp src/own_sound.cpp src/placed_sound.cpp src/rear_music.cpp src/room.cpp src/volume_sink.cpp DEPS openmoo2::core openmoo2::formats)
