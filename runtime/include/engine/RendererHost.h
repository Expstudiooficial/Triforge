#pragma once
#include "engine/GlRenderer.h"
#include "engine/Input.h"
#include "engine/Platform.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine {

// Renderer host: the integration surface between the runtime and an editor
// shell (Nexo's Dear ImGui editor). Dependency-free: no ImGui headers,
// texture ids are plain integers usable directly as ImTextureID.
//
// Two viewport paths:
//  - CPU path: the editor's SoftwareViewport bridge produces tightly
//    packed RGBA8 + generation + dimensions; uploadCpuFrame() uploads it
//    to a GL texture, re-uploading only when generation or size changes.
//    Row 0 is the top row; display with default UVs (flipY = false).
//  - Direct path: renderSceneToTexture() renders the scene into a GL FBO
//    texture. GL textures are bottom-up, so the editor must flip V
//    (flipY = true, e.g. ImGui UV (0,1)-(1,0)).
// The host also owns the window/event-loop interface: pollInput() feeds an
// InputSystem, presentScene() draws + swaps, present() swaps only (editor
// drew its own UI into the back buffer first).
//
// The host does not own the window; the editor/runtime that created it
// keeps it alive longer than the host. Requires a native X11 window for
// GL paths; failures return ok=false with an honest error, never a fake
// texture id.

struct HostTexture {
    bool ok = false;
    std::uint64_t textureId = 0; // ImTextureID-compatible
    int width = 0;
    int height = 0;
    std::uint64_t generation = 0;
    bool flipY = false;
    RenderStats stats;
    std::string error;
};

class RendererHost {
public:
    explicit RendererHost(IWindow& window) : window_(window) {}
    RendererHost(const RendererHost&) = delete;
    RendererHost& operator=(const RendererHost&) = delete;

    IWindow& window() { return window_; }
    const std::string& rendererName() const { return rendererName_; }

    // Begin an input frame, drain window events into `input`.
    // Returns the number of platform events processed.
    std::size_t pollInput(InputSystem& input);

    // CPU viewport path. Same generation + size as last upload returns the
    // cached texture without re-uploading (see uploadCount()).
    HostTexture uploadCpuFrame(const std::uint8_t* rgba, int width, int height,
                               std::uint64_t generation);
    std::uint64_t uploadCount() const { return uploadCount_; }

    // Direct GPU viewport path: render scene into an FBO texture.
    HostTexture renderSceneToTexture(const Scene& scene, Entity cameraEntity,
                                     int width, int height,
                                     const RenderSettings& settings = {});
    std::uint64_t fboRenderCount() const { return fboRenderCount_; }

    // Draw the scene to the window at its current size and swap buffers.
    GlRenderResult presentScene(const Scene& scene, Entity cameraEntity,
                                const RenderSettings& settings = {});

    // Swap buffers only (editor UI already drawn this frame).
    bool present(std::string* error = nullptr);

    // Read a host texture back as tightly packed RGBA8 in GL texture order
    // (CPU uploads: row 0 = top; FBO textures: row 0 = bottom).
    bool readTexture(const HostTexture& texture,
                     std::vector<std::uint8_t>& outRgba,
                     std::string* error = nullptr);

private:
    IWindow& window_;
    GlRenderer gl_;
    std::string rendererName_;
    HostTexture cpuTexture_;
    std::uint64_t uploadCount_ = 0;
    std::uint64_t fboRenderCount_ = 0;
    std::uint64_t fboGeneration_ = 0;
};

} // namespace engine
