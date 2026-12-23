// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "monitor_gpu.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>

#include "openmoo2/render/monitor_look.hpp"
#include "openmoo2/render/scaling.hpp"
#include "sdl_error.hpp"

namespace openmoo2::platform::detail {
namespace {

// Precompiled from shaders/monitor_*.frag.hlsl: DXIL (Direct3D 12), SPIR-V (Vulkan), MSL (Metal). SPIR-V words must be
// 4-byte aligned.
alignas(4) constexpr unsigned char kScanDxil[] = {
#include "shader_blobs/monitor_scan.dxil.inc"
};
alignas(4) constexpr unsigned char kMaskDxil[] = {
#include "shader_blobs/monitor_mask.dxil.inc"
};
alignas(4) constexpr unsigned char kGlowDxil[] = {
#include "shader_blobs/monitor_glow.dxil.inc"
};
alignas(4) constexpr unsigned char kScanSpirv[] = {
#include "shader_blobs/monitor_scan.spv.inc"
};
alignas(4) constexpr unsigned char kMaskSpirv[] = {
#include "shader_blobs/monitor_mask.spv.inc"
};
alignas(4) constexpr unsigned char kGlowSpirv[] = {
#include "shader_blobs/monitor_glow.spv.inc"
};
constexpr unsigned char kScanMsl[] = {
#include "shader_blobs/monitor_scan.msl.inc"
};
constexpr unsigned char kMaskMsl[] = {
#include "shader_blobs/monitor_mask.msl.inc"
};
constexpr unsigned char kGlowMsl[] = {
#include "shader_blobs/monitor_glow.msl.inc"
};

// The compiled shaders of one format of the graphics driver.
struct Blob {
    const unsigned char* code;
    std::size_t size;
};
struct Format {
    SDL_GPUShaderFormat format;
    const char* entry;  // SPIRV-Cross renames main to main0 for Metal
    Blob scan;
    Blob mask;
    Blob glow;
};
constexpr Format kFormats[] = {
    {SDL_GPU_SHADERFORMAT_DXIL,
     "main",
     {kScanDxil, sizeof kScanDxil},
     {kMaskDxil, sizeof kMaskDxil},
     {kGlowDxil, sizeof kGlowDxil}},
    {SDL_GPU_SHADERFORMAT_SPIRV,
     "main",
     {kScanSpirv, sizeof kScanSpirv},
     {kMaskSpirv, sizeof kMaskSpirv},
     {kGlowSpirv, sizeof kGlowSpirv}},
    {SDL_GPU_SHADERFORMAT_MSL,
     "main0",
     {kScanMsl, sizeof kScanMsl},
     {kMaskMsl, sizeof kMaskMsl},
     {kGlowMsl, sizeof kGlowMsl}},
};

// The three float4 of the shaders' uniform block.
struct Uniforms {
    float g0[4];  // source grid w, h, destination w, h
    float g1[4];  // scan and mask: scanlines, stripes, curve k, corners; glow: taps, cell, gain
    float g2[4];  // scan and mask: scanline gain, stripe gain, one dark row per row, soft edge
};

constexpr float kGlowMaxAdd = 0.5F;  // strength 100 adds half the blurred picture: more washes the colours out

// Keeps the average brightness roughly: half of the exact compensation (the other half would clip whites).
float half_gain(float average) {
    return 1.0F + (0.5F * (1.0F / std::max(average, 0.25F) - 1.0F));
}

float share(int percent) {
    return static_cast<float>(std::clamp(percent, 0, 100)) / 100.0F;
}

SDL_FRect whole(render::Size size) {
    return {0.0F, 0.0F, static_cast<float>(size.w), static_cast<float>(size.h)};
}

}  // namespace

// Loads the three shaders for the graphics driver; the error says why not.
std::string MonitorPasses::create(SDL_Renderer* renderer) {
    destroy();
    renderer_ = renderer;
    device_ = SDL_GetGPURendererDevice(renderer);
    if (device_ == nullptr) {
        return std::format("no graphics device behind the renderer: {}", SDL_GetError());
    }
    const SDL_GPUShaderFormat have = SDL_GetGPUShaderFormats(device_);
    const auto* format = std::ranges::find_if(kFormats, [have](const Format& f) { return (have & f.format) != 0; });
    if (format == std::end(kFormats)) {
        return std::format("no shader for the formats 0x{:x} of this graphics driver",
                           static_cast<std::uint64_t>(have));
    }
    std::string error;
    const auto load = [&](const Blob& blob, const char* what, SDL_GPUShader*& shader, SDL_GPURenderState*& state) {
        if (!error.empty()) {
            return;
        }
        SDL_GPUShaderCreateInfo ci{};
        ci.code = blob.code;
        ci.code_size = blob.size;
        ci.entrypoint = format->entry;
        ci.format = format->format;
        ci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        ci.num_samplers = 1;
        ci.num_uniform_buffers = 1;
        shader = SDL_CreateGPUShader(device_, &ci);
        if (shader != nullptr) {
            SDL_GPURenderStateCreateInfo info{};
            info.fragment_shader = shader;
            state = SDL_CreateGPURenderState(renderer_, &info);
        }
        if (state == nullptr) {
            error = std::format("the shader '{}' does not load: {}", what, SDL_GetError());
        }
    };
    load(format->scan, "scan", scan_shader_, scan_state_);
    load(format->mask, "mask", mask_shader_, mask_state_);
    load(format->glow, "glow", glow_shader_, glow_state_);
    if (!error.empty()) {
        destroy();
    }
    OPENMOO2_LOG_DEBUG("platform", "old monitor look: shaders loaded, format {:#x}",
                       static_cast<std::uint64_t>(format->format));
    return error;
}

// Frees textures, states and shaders.
void MonitorPasses::destroy() noexcept {
    for (SDL_Texture** texture : {&mid_, &small_}) {
        SDL_DestroyTexture(*texture);
        *texture = nullptr;
    }
    mid_size_ = small_size_ = {};
    for (SDL_GPURenderState** state : {&scan_state_, &mask_state_, &glow_state_}) {
        if (*state != nullptr) {
            SDL_DestroyGPURenderState(*state);
            *state = nullptr;
        }
    }
    for (SDL_GPUShader** shader : {&scan_shader_, &mask_shader_, &glow_shader_}) {
        if (*shader != nullptr) {
            SDL_ReleaseGPUShader(device_, *shader);
            *shader = nullptr;
        }
    }
    device_ = nullptr;
    renderer_ = nullptr;
}

// A render target of this size, made anew when the size changes.
SDL_Texture* MonitorPasses::target(SDL_Texture*& texture, render::Size& held, render::Size size, SDL_BlendMode blend) {
    if (texture != nullptr && held == size) {
        return texture;
    }
    OPENMOO2_LOG_TRACE("platform", "old monitor look: render target {}x{}", size.w, size.h);
    SDL_DestroyTexture(texture);
    texture = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, size.w, size.h);
    held = size;
    if (texture == nullptr || !SDL_SetTextureBlendMode(texture, blend) ||
        !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR)) {
        warn_sdl_error("SDL_CreateTexture", std::format("monitor look {}x{}", size.w, size.h));
    }
    return texture;
}

// Draws the picture with the look: scanlines, glow from a small copy, colour stripes.
bool MonitorPasses::draw(SDL_Texture* source, render::Rect dest, render::Size canvas, const MonitorValues& values,
                         bool cheap) {
    if (!ready() || dest.empty()) {
        return false;
    }
    const SDL_FRect out{static_cast<float>(dest.x), static_cast<float>(dest.y), static_cast<float>(dest.w),
                        static_cast<float>(dest.h)};
    const render::Size shown{dest.w, dest.h};
    Uniforms u{};
    u.g0[0] = static_cast<float>(canvas.w);
    u.g0[1] = static_cast<float>(canvas.h);
    u.g0[2] = static_cast<float>(dest.w);
    u.g0[3] = static_cast<float>(dest.h);
    u.g1[0] = share(values.scanlines);
    u.g1[1] = share(values.stripes);
    u.g1[2] = share(values.curve) * static_cast<float>(render::kCurvePercentAtFull) / 100.0F;  // as unbend()
    u.g1[3] = share(values.corners);
    u.g2[0] = half_gain(1.0F - (share(values.scanlines) / 2.0F));
    u.g2[1] = half_gain(1.0F - (0.4F * share(values.stripes)));
    // Exactly two window pixels per pixel of the game: every second window row is the dark one.
    u.g2[2] = std::abs(dest.h - (2 * canvas.h)) * 100 <= canvas.h ? 1.0F : 0.0F;
    if (!SDL_SetGPURenderStateFragmentUniforms(scan_state_, 0, &u, sizeof u) ||
        !SDL_SetGPURenderStateFragmentUniforms(mask_state_, 0, &u, sizeof u)) {
        return false;
    }
    const auto pass = [&](SDL_GPURenderState* state, SDL_Texture* from, const SDL_FRect& to) {
        const bool ok = SDL_SetGPURenderState(renderer_, state) && SDL_RenderTexture(renderer_, from, nullptr, &to);
        SDL_SetGPURenderState(renderer_, nullptr);
        return ok;
    };
    if (values.stripes <= 0 && values.glow <= 0) {
        return pass(scan_state_, source, out);
    }
    SDL_Texture* mid = target(mid_, mid_size_, shown, SDL_BLENDMODE_NONE);
    bool ok = mid != nullptr && SDL_SetRenderTarget(renderer_, mid) && pass(scan_state_, source, whole(shown));
    if (ok && values.glow > 0) {
        const render::GlowGeometry g = render::glow_geometry(dest.h, cheap);
        const render::Size size{std::max(dest.w / g.divisor, 1), std::max(dest.h / g.divisor, 1)};
        SDL_Texture* small = target(small_, small_size_, size, SDL_BLENDMODE_ADD);
        Uniforms gu = u;
        gu.g1[0] = static_cast<float>(g.taps);
        gu.g1[1] = static_cast<float>(g.divisor);
        gu.g1[2] = 1.0F;  // the bright parts are averaged: the strength alone decides how much is added
        ok = small != nullptr && SDL_SetRenderTarget(renderer_, small) &&
             SDL_SetGPURenderStateFragmentUniforms(glow_state_, 0, &gu, sizeof gu) &&
             pass(glow_state_, mid, whole(size));
    }
    ok = SDL_SetRenderTarget(renderer_, nullptr) && ok;
    if (!ok) {
        return false;
    }
    ok = values.stripes > 0 ? pass(mask_state_, mid, out) : SDL_RenderTexture(renderer_, mid, nullptr, &out);
    if (ok && values.glow > 0) {
        const auto level = static_cast<std::uint8_t>(std::lround(share(values.glow) * kGlowMaxAdd * 255.0F));
        ok = SDL_SetTextureColorMod(small_, level, level, level) && SDL_RenderTexture(renderer_, small_, nullptr, &out);
    }
    return ok;
}

}  // namespace openmoo2::platform::detail
