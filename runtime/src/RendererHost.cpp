#include "engine/RendererHost.h"

namespace engine {

std::size_t RendererHost::pollInput(InputSystem& input) {
    input.beginFrame();
    std::vector<Event> events;
    window_.pollEvents(events);
    for (const Event& e : events) input.handleEvent(e);
    return events.size();
}

HostTexture RendererHost::uploadCpuFrame(const std::uint8_t* rgba, int width,
                                         int height, std::uint64_t generation) {
    if (cpuTexture_.ok && cpuTexture_.generation == generation &&
        cpuTexture_.width == width && cpuTexture_.height == height) {
        return cpuTexture_; // cached: no re-upload for unchanged generation
    }
    GlTextureResult uploaded = gl_.uploadRgbaTexture(window_, rgba, width, height);
    HostTexture result;
    result.ok = uploaded.ok;
    result.textureId = uploaded.textureId;
    result.width = uploaded.width;
    result.height = uploaded.height;
    result.generation = generation;
    result.flipY = uploaded.flipY;
    result.stats = uploaded.stats;
    result.error = uploaded.error;
    if (result.ok) {
        cpuTexture_ = result;
        ++uploadCount_;
        if (!uploaded.renderer.empty()) rendererName_ = uploaded.renderer;
    }
    return result;
}

HostTexture RendererHost::renderSceneToTexture(const Scene& scene,
                                               Entity cameraEntity, int width,
                                               int height,
                                               const RenderSettings& settings) {
    GlTextureResult rendered =
        gl_.renderToTexture(window_, scene, cameraEntity, width, height, settings);
    HostTexture result;
    result.ok = rendered.ok;
    result.textureId = rendered.textureId;
    result.width = rendered.width;
    result.height = rendered.height;
    result.generation = ++fboGeneration_;
    result.flipY = rendered.flipY;
    result.stats = rendered.stats;
    result.error = rendered.error;
    if (result.ok) {
        ++fboRenderCount_;
        if (!rendered.renderer.empty()) rendererName_ = rendered.renderer;
    }
    return result;
}

GlRenderResult RendererHost::presentScene(const Scene& scene, Entity cameraEntity,
                                          const RenderSettings& settings) {
    GlRenderResult result = gl_.presentFrame(window_, scene, cameraEntity, settings);
    if (result.ok && !result.renderer.empty()) rendererName_ = result.renderer;
    return result;
}

bool RendererHost::present(std::string* error) {
    return gl_.present(window_, error);
}

bool RendererHost::readTexture(const HostTexture& texture,
                               std::vector<std::uint8_t>& outRgba,
                               std::string* error) {
    return gl_.readTexturePixels(window_, texture.textureId, texture.width,
                                 texture.height, outRgba, error);
}

} // namespace engine
