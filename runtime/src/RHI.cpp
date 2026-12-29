#include "engine/RHI.h"
#include "engine/VulkanProbe.h"

namespace engine::rhi {

Capabilities SoftwareDevice::capabilities() const {
    return {Backend::Software, true,
            "software rasterizer available (CPU, deterministic)",
            false, false, 8192};
}
BufferHandle SoftwareDevice::createBuffer(const BufferDesc& desc) {
    return desc.sizeBytes > 0 ? BufferHandle{nextId_++} : BufferHandle{};
}
TextureHandle SoftwareDevice::createTexture(const TextureDesc& desc) {
    return (desc.width > 0 && desc.height > 0) ? TextureHandle{nextId_++} : TextureHandle{};
}
PipelineHandle SoftwareDevice::createPipeline(const PipelineDesc&) {
    return PipelineHandle{nextId_++};
}

Capabilities VulkanDevice::capabilities() const {
    // Probe the system loader honestly; rendering is still not implemented,
    // so available stays false even when the loader exists.
    VulkanProbeResult probe = probeVulkan();
    return {Backend::Vulkan, false,
            "rendering unavailable: " + probe.status,
            false, false, 0};
}
BufferHandle VulkanDevice::createBuffer(const BufferDesc&) { return {}; }
TextureHandle VulkanDevice::createTexture(const TextureDesc&) { return {}; }
PipelineHandle VulkanDevice::createPipeline(const PipelineDesc&) { return {}; }

std::unique_ptr<IDevice> createDevice(Backend backend) {
    switch (backend) {
        case Backend::Software: return std::make_unique<SoftwareDevice>();
        case Backend::Vulkan: return std::make_unique<VulkanDevice>();
        case Backend::D3D12:
        case Backend::Metal: return std::make_unique<VulkanDevice>(); // placeholder stub type
    }
    return nullptr;
}
const char* backendName(Backend backend) {
    switch (backend) {
        case Backend::Software: return "software";
        case Backend::Vulkan: return "vulkan";
        case Backend::D3D12: return "d3d12";
        case Backend::Metal: return "metal";
    }
    return "unknown";
}

} // namespace engine::rhi
