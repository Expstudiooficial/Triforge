#pragma once
#include "engine/Platform.h"
#include "engine/Renderer.h"
#include "engine/Scene.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine {

// OpenGL renderer backend (GLX on X11, WGL on Win32, offscreen OpenGL ES 3/EGL on Android).
//
// Renders the same scene the software rasterizer renders — cube/plane/
// sphere/glTF meshes, PBR (Cook-Torrance GGX + ACES) or Lambert shading,
// directional shadow map with 3x3 PCF, up to 4 point lights, sky gradient,
// depth test — with GLSL shaders compiled at runtime. Paths:
//  - render(): draw to the window, read the frame back, present it.
//  - presentFrame(): draw to the window back buffer and swap, no readback
//    (the real-time play loop path).
//  - renderToTexture(): draw into an FBO color texture for editor viewport
//    display (ImTextureID-compatible id; texture is bottom-up, flip UVs).
//  - uploadRgbaTexture(): upload a tightly packed RGBA8 CPU buffer (the
//    Nexo SoftwareViewport bridge path; row 0 = top, no UV flip).
//  - presentImage(): blit a CPU Image to the window (fullscreen quad).
// Main pass supports frustum culling, distance LOD and instanced draws
// (RenderSettings toggles); the shadow pass always draws every caster at
// full detail. See RenderStats for what the counters include.
// Post-processing (RenderSettings bloom/fxaa/vignette/saturation/
// contrast; all neutral by default = direct draw, unchanged): when any
// feature is on, the scene renders into a cached linear HDR FBO
// (RGBA16F + depth, RGBA8 fallback if the float target is incomplete)
// with tone mapping deferred in the sky/mesh shaders, bloom is built by
// a half-resolution bright pass + separable blur ping-pong, and a
// fullscreen composite (bloom add, ACES if PBR, grading, vignette, FXAA)
// writes to the original target, so render()/presentFrame()/
// renderToTexture() all support it. Particles draw into the HDR target
// and are tone mapped with the scene. RenderStats::postApplied /
// hdrTarget report what actually ran: if post resources cannot be
// allocated the frame falls back to a direct non-post draw (both false),
// and hdrTarget is false on the RGBA8 fallback. MeshRenderer emissive *
// emissiveIntensity is added before tone mapping in both paths.
// Meshes and albedo textures are cached on the GPU keyed by uid+version
// (Scene::meshMutable/textureMutable bump the version). It is a real
// graphics-API path, but the driver may be a software
// implementation (e.g. Mesa llvmpipe under Xvfb): the renderer string is
// reported verbatim and must never be described as hardware GPU unless it
// actually is one.
//
// Android builds use an EGL ES3 pbuffer with HeadlessWindow and renderToTexture,
// readTexturePixels, or render (offscreen readback). The same shader math
// is translated to GLSL ES 300; actual GL_RENDERER identifies the driver.
// Native swap/present calls are explicitly unsupported in this offscreen backend.
// No GL headers or link-time GL dependency: libGL is dlopened and the
// GL/GLX and EGL/ES ABI declarations are local. GLX requires a native X11
// window; EGL preview accepts HeadlessWindow and has no visible swapchain.
// Desktop WGL uses a native Win32 drawable; Android remains an offscreen EGL renderer without a native swapchain. The context and
// programs are cached across calls; destroy the renderer before its window
// and keep EGL calls/destruction on the owning worker thread.

struct GlRenderResult {
    bool ok = false;
    Image image;                 // valid when ok and readback requested
    RenderStats stats;
    std::string vendor;          // GL_VENDOR, verbatim
    std::string renderer;        // GL_RENDERER, verbatim (may be llvmpipe)
    std::string version;         // GL_VERSION, verbatim
    std::string glslVersion;     // GL_SHADING_LANGUAGE_VERSION, verbatim
    std::string error;           // honest reason when !ok
};

// Result of renderToTexture / uploadRgbaTexture. `textureId` is the GL
// texture name as an integer, directly usable as ImTextureID.
struct GlTextureResult {
    bool ok = false;
    std::uint64_t textureId = 0;
    int width = 0;
    int height = 0;
    bool flipY = false; // true for FBO textures (bottom-up), false for CPU uploads
    RenderStats stats;
    std::string renderer;
    std::string error;
};

// GPU resource cache statistics (v0.5): meshes/textures are uploaded once
// per (uid, version) and reused across frames/passes until invalidated.
struct GlCacheStats {
    std::size_t meshesCached = 0;
    std::size_t meshUploads = 0;
    std::size_t meshHits = 0;
    std::size_t texturesCached = 0;
    std::size_t textureUploads = 0;
    std::size_t textureHits = 0;
};

class GlRenderer {
public:
    GlRenderer();
    ~GlRenderer();
    GlRenderer(const GlRenderer&) = delete;
    GlRenderer& operator=(const GlRenderer&) = delete;

    // Draw into the window at width x height (window must be at least that
    // large), read the frame back into result.image, then present it.
    GlRenderResult render(IWindow& window, const Scene& scene, Entity cameraEntity,
                          int width, int height,
                          const RenderSettings& settings = {}) const;

    // Draw into the window at its current size and swap buffers. No
    // readback; stats.milliseconds is submit+swap CPU time.
    GlRenderResult presentFrame(IWindow& window, const Scene& scene,
                                Entity cameraEntity,
                                const RenderSettings& settings = {}) const;

    // Swap buffers without drawing (editor drew its own UI this frame).
    // Returns false + error when no context exists yet for this window.
    bool present(IWindow& window, std::string* error = nullptr) const;

    // Blit a CPU Image (display-space Vec3 pixels, row 0 = top, values
    // clamped to [0,1]) to the window as a fullscreen textured quad,
    // stretched to the window size, then swap buffers. For presenting
    // software-rendered frames / HUD overlays through the GL window.
    // The texture and shader program are cached between calls.
    bool presentImage(IWindow& window, const Image& image,
                      std::string* error = nullptr) const;

    // Draw the scene into a cached FBO color texture (reallocated on size
    // change) and return its id for editor viewport display.
    GlTextureResult renderToTexture(IWindow& window, const Scene& scene,
                                    Entity cameraEntity, int width, int height,
                                    const RenderSettings& settings = {}) const;

    // Upload a tightly packed RGBA8 buffer (width*height*4 bytes, row 0 =
    // top) into a cached texture (reallocated on size change).
    GlTextureResult uploadRgbaTexture(IWindow& window,
                                      const std::uint8_t* rgba, int width,
                                      int height) const;

    // Cache statistics since construction/last clearCache().
    GlCacheStats cacheStats() const;
    // Drop all cached GPU meshes/textures (next draw re-uploads).
    void clearCache() const;

    // Read a texture's pixels back as tightly packed RGBA8 in GL texture
    // order (row 0 = first row stored; for CPU uploads that is the top row,
    // for FBO textures the bottom row). Test/verification helper.
    bool readTexturePixels(IWindow& window, std::uint64_t textureId, int width,
                           int height, std::vector<std::uint8_t>& outRgba,
                           std::string* error = nullptr) const;

private:
    struct Impl;
    mutable std::unique_ptr<Impl> impl_;
};

} // namespace engine
