// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Internal: the passes of the old monitor look (#307) on SDL's "gpu" renderer. Adapted from OpenA4's effect chain.
#include <SDL3/SDL.h>

#include <string>

#include "openmoo2/core/monitor_settings.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::platform::detail {

class MonitorPasses {
public:
    MonitorPasses() = default;
    MonitorPasses(const MonitorPasses&) = delete;
    MonitorPasses& operator=(const MonitorPasses&) = delete;
    MonitorPasses(MonitorPasses&&) = delete;
    MonitorPasses& operator=(MonitorPasses&&) = delete;
    ~MonitorPasses() { destroy(); }

    // Loads the shaders into a "gpu" renderer. Empty = ready; else why the look is not possible here.
    [[nodiscard]] std::string create(SDL_Renderer* renderer);
    void destroy() noexcept;
    [[nodiscard]] bool ready() const noexcept { return glow_state_ != nullptr; }

    // Draws `source` (the picture of `canvas` game pixels) into `dest` with `values`. False: nothing usable was drawn,
    // the caller draws the plain picture.
    [[nodiscard]] bool draw(SDL_Texture* source, render::Rect dest, render::Size canvas, const MonitorValues& values,
                            bool cheap);

private:
    SDL_Texture* target(SDL_Texture*& texture, render::Size& held, render::Size size, SDL_BlendMode blend);

    SDL_Renderer* renderer_ = nullptr;
    SDL_GPUDevice* device_ = nullptr;
    SDL_GPUShader* scan_shader_ = nullptr;
    SDL_GPUShader* mask_shader_ = nullptr;
    SDL_GPUShader* glow_shader_ = nullptr;
    SDL_GPURenderState* scan_state_ = nullptr;
    SDL_GPURenderState* mask_state_ = nullptr;
    SDL_GPURenderState* glow_state_ = nullptr;
    SDL_Texture* mid_ = nullptr;    // the first pass in window pixels, read by the stripes and the glow
    SDL_Texture* small_ = nullptr;  // the glow, added over the picture
    render::Size mid_size_{};
    render::Size small_size_{};
};

}  // namespace openmoo2::platform::detail
