#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace engine::rhi {

// Render Hardware Interface: the boundary between engine and GPU APIs.
// v0.1 defines the concepts and ships a software device + a Vulkan stub.
// No GPU backend renders yet; capabilities report that honestly.

enum class Backend { Software, Vulkan, D3D12, Metal };

struct Capabilities {
    Backend backend = Backend::Software;
    bool available = false;
    std::string status;
    bool supportsCompute = false;
    bool supportsRayTracing = false;
    std::uint32_t maxTextureSize = 0;
};

struct BufferHandle { std::uint64_t id = 0; bool valid() const { return id != 0; } };
struct TextureHandle { std::uint64_t id = 0; bool valid() const { return id != 0; } };
struct PipelineHandle { std::uint64_t id = 0; bool valid() const { return id != 0; } };

enum class BufferUsage { Vertex, Index, Uniform, Storage };
struct BufferDesc {
    std::size_t sizeBytes = 0;
    BufferUsage usage = BufferUsage::Vertex;
};
struct TextureDesc {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t mipLevels = 1;
};
struct PipelineDesc {
    std::string vertexShaderName;
    std::string fragmentShaderName;
    bool depthTest = true;
    bool depthWrite = true;
};

class IDevice {
public:
    virtual ~IDevice() = default;
    virtual Capabilities capabilities() const = 0;
    virtual BufferHandle createBuffer(const BufferDesc& desc) = 0;
    virtual TextureHandle createTexture(const TextureDesc& desc) = 0;
    virtual PipelineHandle createPipeline(const PipelineDesc& desc) = 0;
};

// CPU device: always available, backs the software rasterizer path.
class SoftwareDevice final : public IDevice {
public:
    Capabilities capabilities() const override;
    BufferHandle createBuffer(const BufferDesc& desc) override;
    TextureHandle createTexture(const TextureDesc& desc) override;
    PipelineHandle createPipeline(const PipelineDesc& desc) override;
private:
    std::uint64_t nextId_ = 1;
};

// Vulkan device skeleton. v0.1 does not link the Vulkan SDK, so this
// reports unavailable with a clear reason instead of pretending to work.
// v0.2 replaces the stub with instance/device/swapchain creation.
class VulkanDevice final : public IDevice {
public:
    Capabilities capabilities() const override;
    BufferHandle createBuffer(const BufferDesc& desc) override;
    TextureHandle createTexture(const TextureDesc& desc) override;
    PipelineHandle createPipeline(const PipelineDesc& desc) override;
};

std::unique_ptr<IDevice> createDevice(Backend backend);
const char* backendName(Backend backend);

} // namespace engine::rhi
