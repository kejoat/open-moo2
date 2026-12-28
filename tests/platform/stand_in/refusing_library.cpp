// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Has the functions of OpenAL Soft that we use, and refuses (#1878): every sound of 11,025 samples a second, and every
// change of the way to listen. Other sounds "play" for ever and are silent. Our own words, no code of the library.
#include <cstring>

#if defined(_WIN32)
#define STAND_IN extern "C" __declspec(dllexport)
#else
#define STAND_IN extern "C" __attribute__((visibility("default")))
#endif

// The types by which the program calls these functions: the sanitizer compares them.
struct ALCdevice {};
struct ALCcontext {};

namespace {
ALCdevice the_device;
ALCcontext the_context;
int error = 0;         // the last one
unsigned names = 0;    // of sources and buffers
int playing = 0x1012;  // AL_PLAYING of every source, AL_STOPPED after a stop
constexpr int kRefusedRate = 11025;
constexpr int kOutOfMemory = 0xA005;
}  // namespace

STAND_IN ALCdevice* alcLoopbackOpenDeviceSOFT(const char*) noexcept {
    return &the_device;
}
STAND_IN void alcRenderSamplesSOFT(ALCdevice*, void* out, int samples) noexcept {
    std::memset(out, 0, static_cast<std::size_t>(samples) * 2 * sizeof(float));
}
STAND_IN char alcResetDeviceSOFT(ALCdevice*, const int*) noexcept {
    return 0;
}
STAND_IN char alcCloseDevice(ALCdevice*) noexcept {
    return 1;
}
STAND_IN ALCcontext* alcCreateContext(ALCdevice*, const int*) noexcept {
    return &the_context;
}
STAND_IN void alcDestroyContext(ALCcontext*) noexcept {}
STAND_IN char alcMakeContextCurrent(ALCcontext*) noexcept {
    return 1;
}
STAND_IN char alcIsExtensionPresent(ALCdevice*, const char*) noexcept {
    return 1;
}
STAND_IN void alcGetIntegerv(ALCdevice*, int, int, int* values) noexcept {
    *values = 1;
}
STAND_IN int alGetError() noexcept {
    const int last = error;
    error = 0;
    return last;
}
STAND_IN const char* alGetString(int) noexcept {
    return "stand-in";
}
STAND_IN int alGetInteger(int) noexcept {
    return 0;
}
STAND_IN void alListenerf(int, float) noexcept {}
STAND_IN void alDistanceModel(int) noexcept {}
STAND_IN void alGenSources(int, unsigned* name) noexcept {
    *name = ++names;
}
STAND_IN void alDeleteSources(int, const unsigned*) noexcept {}
STAND_IN void alGenBuffers(int, unsigned* name) noexcept {
    *name = ++names;
}
STAND_IN void alDeleteBuffers(int, const unsigned*) noexcept {}
STAND_IN void alBufferData(unsigned, int, const void*, int, int rate) noexcept {
    error = rate == kRefusedRate ? kOutOfMemory : error;
}
STAND_IN void alSourcei(unsigned, int, int) noexcept {}
STAND_IN void alSourcef(unsigned, int, float) noexcept {}
STAND_IN void alSource3f(unsigned, int, float, float, float) noexcept {}
STAND_IN void alGetSourcei(unsigned, int what, int* value) noexcept {
    *value = what == 0x1010 ? playing : 0;  // AL_SOURCE_STATE, else the place in the sound
}
STAND_IN void alSourcePlay(unsigned) noexcept {
    playing = 0x1012;
}
STAND_IN void alSourceStop(unsigned) noexcept {}
