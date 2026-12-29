#pragma once
#include "engine/Renderer.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <string>
#include <utility>
namespace triforge::runtime {

// Ultra is an opt-in spatial supersampling (SSAA) path, not a GPU capability claim.
// Budgets limit internal render-target pixels; they are not whole-app memory limits.
struct UltraLimits {
    int maxDimension = 4096;
    std::uint64_t maxRenderPixels = 8'388'608;
    int requestedScale = 2;  // 2 = 4 shaded samples per output pixel
    int shadowMapSize = 2048; // native graphics backends may cap this further
    static UltraLimits desktop() { return {}; }
    static UltraLimits mobile() { return {3072, 4'194'304, 2, 1024}; }
};

struct UltraPlan {
    bool valid = false;
    int width = 0, height = 0, renderWidth = 0, renderHeight = 0;
    int scale = 0, requestedScale = 0, shadowMapSize = 0;
    std::uint64_t renderPixels = 0;
    bool fxaaFallback() const { return valid && scale == 1; }
    bool reduced() const { return valid && scale < requestedScale; }
};

inline UltraPlan planUltra(int width, int height, UltraLimits limits = {}) {
    UltraPlan p;
    const auto dimension = std::clamp(limits.maxDimension, 1, 8192);
    const auto pixels = std::min<std::uint64_t>(limits.maxRenderPixels, 16'777'216);
    if (width <= 0 || height <= 0 || width > dimension || height > dimension ||
        static_cast<std::uint64_t>(width) * height > pixels) return p;
    p.valid = true; p.width = width; p.height = height;
    p.requestedScale = std::clamp(limits.requestedScale, 1, 4);
    p.shadowMapSize = std::clamp(limits.shadowMapSize, 256, 4096);
    for (int s = p.requestedScale; s >= 1; --s) {
        const auto w = width * s, h = height * s;
        const auto n = static_cast<std::uint64_t>(w) * h;
        if (w <= dimension && h <= dimension && n <= pixels) {
            p.scale = s; p.renderWidth = w; p.renderHeight = h; p.renderPixels = n;
            return p;
        }
    }
    return {};
}

// Preserve authored exposure/grading/bloom strength, lights and particles.
// Explicit Ultra turns on PBR, procedural sky, HDR bloom and shadows, retains
// higher detail farther away, and substitutes SSAA for FXAA where available.
inline engine::RenderSettings ultraSettings(const UltraPlan& p, engine::RenderSettings style = {}) {
    style.shading = engine::ShadingModel::Pbr;
    style.proceduralSky = true;
    style.shadows = true;
    style.shadowMapSize = p.shadowMapSize;
    style.bloom = true;
    style.fxaa = p.fxaaFallback();
    style.lodDistanceScale = std::isfinite(style.lodDistanceScale)
        ? std::max(2.0f, style.lodDistanceScale) : 2.0f;
    return style;
}

inline float finiteDisplay(float x) {
    return std::isfinite(x) ? std::clamp(x, 0.0f, 1.0f) : 0.0f;
}
// v0.9 PBR renderer uses display gamma 1/2.2 after ACES. Decode that
// approximate transfer curve before averaging; this avoids dark silhouettes
// from naively averaging already encoded colors. Output uses the same gamma.
inline float decodeDisplay(float x) { return std::pow(finiteDisplay(x), 2.2f); }
inline float encodeDisplay(float x) { return std::pow(finiteDisplay(x), 1.0f / 2.2f); }

inline bool validResolveInput(const engine::Image& src, const UltraPlan& p) {
    if (!p.valid || p.scale < 1 || p.scale > 4 || p.width < 1 || p.height < 1 ||
        p.width > 8192 || p.height > 8192 || p.renderWidth > 8192 || p.renderHeight > 8192 ||
        p.renderWidth != p.width * p.scale || p.renderHeight != p.height * p.scale ||
        src.width != p.renderWidth || src.height != p.renderHeight) return false;
    const auto n = static_cast<std::uint64_t>(src.width) * src.height;
    return n == p.renderPixels && n <= 16'777'216 && n == src.pixels.size();
}

// Resolve any compatible display-space Image, including one produced by a
// native GPU readback in the correct row order. No GPU readback is required
// for the CPU path. Invalid arguments leave output unchanged.
inline bool resolveUltra(const engine::Image& src, const UltraPlan& p, engine::Image& out) {
    if (!validResolveInput(src, p)) return false;
    if (p.scale == 1) { out = src; return true; }
    engine::Image resolved(p.width, p.height);
    const int scale = p.scale;
    const float reciprocal = 1.0f / static_cast<float>(scale * scale);
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
            engine::Vec3 sum{};
            for (int sy = 0; sy < scale; ++sy) {
                for (int sx = 0; sx < scale; ++sx) {
                    const auto c = src.at(x * scale + sx, y * scale + sy);
                    sum += engine::Vec3{decodeDisplay(c.x), decodeDisplay(c.y), decodeDisplay(c.z)};
                }
            }
            resolved.at(x,y) = {encodeDisplay(sum.x * reciprocal), encodeDisplay(sum.y * reciprocal),
                                encodeDisplay(sum.z * reciprocal)};
        }
    }
    out = std::move(resolved);
    return true;
}

struct UltraFrame {
    bool ok = false;
    UltraPlan plan;
    engine::Image image;
    engine::RenderStats renderStats; // actual internal renderer stats
    double resolveMilliseconds = 0;
    double totalMilliseconds = 0; // includes render + resolve; not a GPU timer
    std::string error;
};

inline UltraFrame renderUltraSoftware(const engine::Scene& scene, engine::Entity camera, int width, int height,
                                     engine::RenderSettings style = {}, UltraLimits limits = {}) {
    UltraFrame frame;
    frame.plan = planUltra(width, height, limits);
    if (!frame.plan.valid) {
        frame.error = "Ultra output resolution exceeds render-target budget";
        return frame;
    }
    const auto start = std::chrono::steady_clock::now();
    auto elapsed = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b-a).count(); };
    try {
        auto settings = ultraSettings(frame.plan, style);
        // Current software renderer internally caps shadow maps at 1024.
        settings.shadowMapSize = std::min(settings.shadowMapSize, 1024);
        // Ambient contact lighting is bounded separately from the SSAA target.
        // Use the cheaper kernel under mobile-style render budgets; the renderer
        // reports whether its optional allocation and pass actually completed.
        settings.ambientOcclusion.enabled = true;
        settings.ambientOcclusion.samples = limits.maxRenderPixels <= 4'194'304 ? 8 : 16;
        settings.ambientOcclusion.maxPixels = std::min<std::uint64_t>(limits.maxRenderPixels,4'194'304);
        auto src = engine::SoftwareRenderer{}.render(scene, camera, frame.plan.renderWidth,
                                                      frame.plan.renderHeight, &frame.renderStats, settings);
        const auto resolveStart = std::chrono::steady_clock::now();
        if (!validResolveInput(src, frame.plan)) {
            frame.error = "Unexpected renderer output";
            return frame;
        }
        if (frame.plan.scale == 1) frame.image = std::move(src);
        else if (!resolveUltra(src, frame.plan, frame.image)) {
            frame.error = "Ultra resolve failed";
            return frame;
        }
        const auto now = std::chrono::steady_clock::now();
        frame.resolveMilliseconds = elapsed(resolveStart, now);
        frame.totalMilliseconds = elapsed(start, now);
        frame.ok = true;
    } catch (const std::bad_alloc&) {
        frame.error = "Ultra render allocation failed; lower render resolution or budget";
    }
    return frame;
}
} // namespace triforge::runtime
