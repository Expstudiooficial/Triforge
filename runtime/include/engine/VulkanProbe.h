#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace engine {

// Honest Vulkan capability probe.
//
// The engine does not link the Vulkan SDK/loader. Instead this probe
// dynamically loads the system Vulkan loader library if present
// (libvulkan.so.1 / vulkan-1.dll), queries the instance API version and
// extension count, then creates a real VkInstance and enumerates physical
// devices and their queue families. That proves what hardware/drivers the
// loader can see on this machine; it does NOT prove rendering — the Vulkan
// rendering backend is not implemented yet, and renderingAvailable is
// therefore always false in this build. Zero devices (no ICD/driver) is a
// normal, honestly reported outcome.

struct VulkanDeviceInfo {
    std::string name;                 // VkPhysicalDeviceProperties.deviceName
    std::uint32_t deviceType = 0;     // VkPhysicalDeviceType enum value
    std::string deviceTypeName;       // "discrete GPU" / "CPU" / ...
    std::uint32_t vendorId = 0;
    std::uint32_t deviceId = 0;
    std::uint32_t apiMajor = 0;
    std::uint32_t apiMinor = 0;
    std::uint32_t apiPatch = 0;
    std::uint32_t queueFamilyCount = 0;
    std::uint32_t totalQueueCount = 0;
    bool hasGraphicsQueue = false;
    bool hasComputeQueue = false;
};

struct VulkanProbeResult {
    bool loaderFound = false;       // system loader library loaded
    bool versionQueried = false;    // vkEnumerateInstanceVersion succeeded
    std::uint32_t apiMajor = 0;
    std::uint32_t apiMinor = 0;
    std::uint32_t apiPatch = 0;
    std::uint32_t instanceExtensionCount = 0; // 0 if not queried/failed
    bool instanceCreated = false;   // vkCreateInstance succeeded
    std::vector<VulkanDeviceInfo> devices; // enumerated physical devices
    std::string deviceStatus;       // why devices list looks the way it does
    bool renderingAvailable = false; // backend not implemented yet
    std::string status;              // human-readable summary with reason
};

VulkanProbeResult probeVulkan();

} // namespace engine
