// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The functions of OpenAL Soft that we use, taken from its file. Nothing links the library.
#define AL_NO_PROTOTYPES
#define ALC_NO_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx.h>

#include <filesystem>

namespace openmoo2::platform {

struct SpatialLibrary {
    LPALCLOOPBACKOPENDEVICESOFT open_device = nullptr;
    LPALCRENDERSAMPLESSOFT render = nullptr;
    LPALCRESETDEVICESOFT reset_device = nullptr;
    LPALCCLOSEDEVICE close_device = nullptr;
    LPALCCREATECONTEXT create_context = nullptr;
    LPALCDESTROYCONTEXT destroy_context = nullptr;
    LPALCMAKECONTEXTCURRENT make_current = nullptr;
    LPALCISEXTENSIONPRESENT has_extension = nullptr;
    LPALCGETINTEGERV device_values = nullptr;
    LPALGETERROR error = nullptr;
    LPALGETSTRING text = nullptr;
    LPALGETINTEGER value = nullptr;
    LPALLISTENERF listener = nullptr;
    LPALDISTANCEMODEL distance_model = nullptr;
    LPALGENSOURCES new_sources = nullptr;
    LPALDELETESOURCES delete_sources = nullptr;
    LPALGENBUFFERS new_buffers = nullptr;
    LPALDELETEBUFFERS delete_buffers = nullptr;
    LPALBUFFERDATA give_samples = nullptr;
    LPALSOURCEI set_int = nullptr;
    LPALSOURCEF set_float = nullptr;
    LPALSOURCE3F set_point = nullptr;
    LPALGETSOURCEI get_int = nullptr;
    LPALSOURCEPLAY play = nullptr;
    LPALSOURCESTOP stop = nullptr;
    LPALGETSTRINGISOFT text_at = nullptr;  // may be missing
    // Effects of the library (#1879); one of them missing = none of them is used.
    LPALGENEFFECTS new_effects = nullptr;
    LPALDELETEEFFECTS delete_effects = nullptr;
    LPALEFFECTI effect_int = nullptr;
    LPALEFFECTF effect_float = nullptr;
    LPALGENAUXILIARYEFFECTSLOTS new_slots = nullptr;
    LPALDELETEAUXILIARYEFFECTSLOTS delete_slots = nullptr;
    LPALAUXILIARYEFFECTSLOTI slot_int = nullptr;
    LPALGENFILTERS new_filters = nullptr;
    LPALDELETEFILTERS delete_filters = nullptr;
    LPALFILTERI filter_int = nullptr;
    LPALFILTERF filter_float = nullptr;
    LPALSOURCE3I set_three = nullptr;
    bool effects = false;
};

// Null with one line in the log when the file is missing, is no library for this system or lacks something. A library
// stays loaded until the program ends: it has threads and memory of its own.
[[nodiscard]] const SpatialLibrary* load_spatial_library(const std::filesystem::path& file);

}  // namespace openmoo2::platform
