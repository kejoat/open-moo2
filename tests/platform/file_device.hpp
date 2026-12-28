// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// For tests that look at what a sound card would get: SDL's driver that writes it into a file. Nothing is heard.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace openmoo2::test {

// The driver that writes into a file, while it lives.
class FileDevice {
public:
    // `channels`: how many speakers it has.
    explicit FileDevice(const std::filesystem::path& file, int channels = 2) {
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "disk", SDL_HINT_OVERRIDE);
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, file.string().c_str(), SDL_HINT_OVERRIDE);
        started_ = SDL_InitSubSystem(SDL_INIT_AUDIO);
        const char* driver = started_ ? SDL_GetCurrentAudioDriver() : nullptr;
        there_ = driver != nullptr && std::string{driver} == "disk";
        if (there_ && channels != 2) {  // who opens it first says how many
            const SDL_AudioSpec spec{SDL_AUDIO_F32, channels, 48000};
            held_ = SDL_OpenAudioDevice(0xFFFFFFFFU, &spec);
        }
    }
    ~FileDevice() {
        let_go();
        if (started_) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
        SDL_ResetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE);
        SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
    }
    FileDevice(const FileDevice&) = delete;
    FileDevice& operator=(const FileDevice&) = delete;
    // The one that opens it next says how many speakers it has.
    void let_go() {
        if (held_ != 0) {
            SDL_CloseAudioDevice(held_);
            held_ = 0;
        }
    }
    [[nodiscard]] bool there() const { return there_; }

private:
    bool started_ = false;
    bool there_ = false;
    SDL_AudioDeviceID held_ = 0;
};

// The samples in the file, by the format of the device.
inline std::vector<float> samples_of(const std::filesystem::path& file, SDL_AudioFormat format) {
    std::ifstream in(file, std::ios::binary);
    std::vector<char> bytes{std::istreambuf_iterator<char>(in), {}};
    std::vector<float> out;
    if (format == SDL_AUDIO_F32) {
        out.resize(bytes.size() / sizeof(float));
        std::copy_n(bytes.begin(), out.size() * sizeof(float), reinterpret_cast<char*>(out.data()));
    } else if (format == SDL_AUDIO_S16) {
        std::vector<std::int16_t> whole(bytes.size() / 2);
        std::copy_n(bytes.begin(), whole.size() * 2, reinterpret_cast<char*>(whole.data()));
        for (const std::int16_t v : whole) {
            out.push_back(static_cast<float>(v) / 32768.0F);
        }
    }
    return out;
}

}  // namespace openmoo2::test
