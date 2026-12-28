// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "spatial_library.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <system_error>
#include <type_traits>

#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#if defined(__linux__)
#include <elf.h>
#endif
#endif

namespace openmoo2::platform {
namespace {

using AnyFunction = void (*)();
std::atomic<int> loaded{0};

#if defined(_WIN32)
using Module = HMODULE;
// By its full path. Windows would open a box for a broken file; what it needs lies beside it, beside us or in the
// system.
Module load_file(const std::filesystem::path& file, std::string& why) {
    DWORD before = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &before);
    const Module module =
        LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    const DWORD error = GetLastError();
    SetThreadErrorMode(before, nullptr);
    if (module == nullptr) {
        why = "Windows error " + std::to_string(error);
    }
    return module;
}
AnyFunction function_of(Module module, const char* name) {
    return reinterpret_cast<AnyFunction>(GetProcAddress(module, name));
}
void unload(Module module) {
    FreeLibrary(module);
}
#else
using Module = void*;
#if defined(__linux__)
// Whether every part that the system will map is really in the file. It does not look itself: the program would end
// with a bus error in a file that was cut off, such as an interrupted copy.
bool whole(const std::filesystem::path& file) {
    std::error_code ec;
    const std::uint64_t size = std::filesystem::file_size(file, ec);
    std::ifstream in(file, std::ios::binary);
    Elf64_Ehdr head{};
    if (ec || !in.read(reinterpret_cast<char*>(&head), sizeof(head)) ||
        std::memcmp(&head.e_ident[0], ELFMAG, SELFMAG) != 0 || head.e_ident[EI_CLASS] != ELFCLASS64 ||
        head.e_phentsize != sizeof(Elf64_Phdr) || !in.seekg(static_cast<std::streamoff>(head.e_phoff))) {
        return false;
    }
    for (int i = 0; i < head.e_phnum; ++i) {
        Elf64_Phdr part{};
        if (!in.read(reinterpret_cast<char*>(&part), sizeof(part)) || part.p_offset > size ||
            part.p_filesz > size - part.p_offset) {
            return false;
        }
    }
    return true;
}
#endif
Module load_file(const std::filesystem::path& file, std::string& why) {
#if defined(__linux__)
    if (!whole(file)) {
        why = "not a whole library of this system";
        return nullptr;
    }
#endif
    Module module = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (module == nullptr) {
        const char* const error = dlerror();
        why = error != nullptr ? error : "no reason given";
    }
    return module;
}
AnyFunction function_of(Module module, const char* name) {
    return reinterpret_cast<AnyFunction>(dlsym(module, name));
}
void unload(Module module) {
    dlclose(module);
}
#endif

// Takes every function; the name of the first one that is missing.
const char* take_functions(Module module, SpatialLibrary& to) {
    const char* missing = nullptr;
    const auto take = [&](auto& place, const char* name) {
        place = reinterpret_cast<std::remove_reference_t<decltype(place)>>(function_of(module, name));
        if (place == nullptr && missing == nullptr) {
            missing = name;
        }
    };
    take(to.open_device, "alcLoopbackOpenDeviceSOFT");
    take(to.render, "alcRenderSamplesSOFT");
    take(to.reset_device, "alcResetDeviceSOFT");
    take(to.close_device, "alcCloseDevice");
    take(to.create_context, "alcCreateContext");
    take(to.destroy_context, "alcDestroyContext");
    take(to.make_current, "alcMakeContextCurrent");
    take(to.has_extension, "alcIsExtensionPresent");
    take(to.device_values, "alcGetIntegerv");
    take(to.error, "alGetError");
    take(to.text, "alGetString");
    take(to.value, "alGetInteger");
    take(to.listener, "alListenerf");
    take(to.distance_model, "alDistanceModel");
    take(to.new_sources, "alGenSources");
    take(to.delete_sources, "alDeleteSources");
    take(to.new_buffers, "alGenBuffers");
    take(to.delete_buffers, "alDeleteBuffers");
    take(to.give_samples, "alBufferData");
    take(to.set_int, "alSourcei");
    take(to.set_float, "alSourcef");
    take(to.set_point, "alSource3f");
    take(to.get_int, "alGetSourcei");
    take(to.play, "alSourcePlay");
    take(to.stop, "alSourceStop");
    if (missing == nullptr) {
        take(to.text_at, "alGetStringiSOFT");
        missing = nullptr;
        take(to.new_effects, "alGenEffects");
        take(to.delete_effects, "alDeleteEffects");
        take(to.effect_int, "alEffecti");
        take(to.effect_float, "alEffectf");
        take(to.new_slots, "alGenAuxiliaryEffectSlots");
        take(to.delete_slots, "alDeleteAuxiliaryEffectSlots");
        take(to.slot_int, "alAuxiliaryEffectSloti");
        take(to.new_filters, "alGenFilters");
        take(to.delete_filters, "alDeleteFilters");
        take(to.filter_int, "alFilteri");
        take(to.filter_float, "alFilterf");
        take(to.set_three, "alSource3i");
        to.effects = missing == nullptr;
        missing = nullptr;
    }
    return missing;
}

std::optional<SpatialLibrary> load(const std::filesystem::path& file) {
    const std::string name = file.filename().string();
    std::error_code ec;
    if (!file.is_absolute()) {  // it would be looked for in the current folder
        OPENMOO2_LOG_WARN("platform",
                          "no folder of the program known for the sound library '{}': sounds have their "
                          "place from left to right only",
                          name);
        return std::nullopt;
    }
    if (!std::filesystem::is_regular_file(file, ec)) {
        OPENMOO2_LOG_WARN("platform", "no {} beside the program: sounds have their place from left to right only",
                          name);
        return std::nullopt;
    }
    std::string why;
    const Module module = load_file(file, why);
    if (module == nullptr) {
        OPENMOO2_LOG_WARN("platform", "{} cannot be loaded ({}): sounds have their place from left to right only", name,
                          why);
        return std::nullopt;
    }
    SpatialLibrary out;
    const char* missing = take_functions(module, out);
    if (missing == nullptr && out.has_extension(nullptr, "ALC_SOFT_loopback") == ALC_FALSE) {
        missing = "ALC_SOFT_loopback";
    }
    if (missing != nullptr) {
        OPENMOO2_LOG_WARN("platform",
                          "{} is not the library we need, it has no {}: sounds have their place from left to "
                          "right only",
                          name, missing);
        unload(module);
        return std::nullopt;
    }
    ++loaded;
    return out;
}

}  // namespace

const SpatialLibrary* load_spatial_library(const std::filesystem::path& file) {
    static std::map<std::filesystem::path, SpatialLibrary> known;
    if (const auto it = known.find(file); it != known.end()) {
        return &it->second;
    }
    const std::optional<SpatialLibrary> now = load(file);
    return now ? &known.emplace(file, *now).first->second : nullptr;
}

int spatial_libraries_loaded() noexcept {
    return loaded;
}

std::filesystem::path spatial_library_file(const std::filesystem::path& program_folder) {
    if (program_folder.empty()) {
        return {};  // a bare name would mean the current folder, which can be one with files of strangers
    }
#if defined(_WIN32)
    return program_folder / "OpenAL32.dll";
#elif defined(__APPLE__)
    return program_folder / "libopenal.1.dylib";
#else
    const std::filesystem::path beside = program_folder / "libopenal.so.1";
    std::error_code ec;
    return std::filesystem::exists(beside, ec) ? beside : program_folder.parent_path() / "lib" / "libopenal.so.1";
#endif
}

}  // namespace openmoo2::platform
