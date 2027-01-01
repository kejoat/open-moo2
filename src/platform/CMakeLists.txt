# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# platform: the only module that uses SDL3 (window, events, presentation; plan: ADR 0004). Its public headers expose no
# SDL types. Adapted from OpenA4's platform module.
find_package(SDL3 CONFIG REQUIRED)

openmoo2_add_module(platform
    SOURCES
        src/audio_device.cpp
        src/audio_stream.cpp
        src/sound_share.cpp
        src/sound_trial.cpp
        src/changed_parts.cpp
        src/dialogs.cpp
        src/display_control.cpp
        src/display_plan.cpp
        src/even_pace.cpp
        src/frame_pace.cpp
        src/frame_tries.cpp
        src/pad_keys.cpp
        src/monitor_gpu.cpp
        src/platform.cpp
        src/session_end.cpp
        src/side_loop.cpp
        src/spatial_library.cpp
        src/spatial_mixer.cpp
        src/system_pointer.cpp
        src/user_folders.cpp
        src/window.cpp
    DEPS openmoo2::core openmoo2::render openmoo2::audio)
target_link_libraries(openmoo2_platform PRIVATE SDL3::SDL3 ${CMAKE_DL_LIBS})
target_include_directories(openmoo2_platform SYSTEM PRIVATE "${OPENMOO2_SPATIAL_HEADERS}")  # OpenAL Soft, never linked
if(WIN32)
    target_link_libraries(openmoo2_platform PRIVATE comctl32)  # session_end.cpp
endif()
