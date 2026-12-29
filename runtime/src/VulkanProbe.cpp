#include "engine/VulkanProbe.h"
#include <cstdio>
#include <cstring>

// Minimal Vulkan loader ABI, declared locally so no SDK headers are needed.
// Only the enumeration entry points used by the probe. Struct layouts follow
// the Vulkan spec exactly for the fields read; VkPhysicalDeviceProperties is
// read through a generously sized buffer at spec-defined offsets so the huge
// limits/sparse structs never need declaring.
namespace {
using VkResult = std::int32_t;
using VkInstance = void*;
using VkPhysicalDevice = void*;
using PFN_vkEnumerateInstanceVersion = VkResult (*)(std::uint32_t* pApiVersion);
struct VkExtensionProperties {
    char extensionName[256];
    std::uint32_t specVersion;
};
using PFN_vkEnumerateInstanceExtensionProperties =
    VkResult (*)(const char* pLayerName, std::uint32_t* pPropertyCount,
                 VkExtensionProperties* pProperties);

struct VkApplicationInfo {
    std::uint32_t sType;
    const void* pNext;
    const char* pApplicationName;
    std::uint32_t applicationVersion;
    const char* pEngineName;
    std::uint32_t engineVersion;
    std::uint32_t apiVersion;
};
struct VkInstanceCreateInfo {
    std::uint32_t sType;
    const void* pNext;
    std::uint32_t flags;
    const VkApplicationInfo* pApplicationInfo;
    std::uint32_t enabledLayerCount;
    const char* const* ppEnabledLayerNames;
    std::uint32_t enabledExtensionCount;
    const char* const* ppEnabledExtensionNames;
};
struct VkQueueFamilyProperties {
    std::uint32_t queueFlags;
    std::uint32_t queueCount;
    std::uint32_t timestampValidBits;
    std::uint32_t minImageTransferGranularity[3];
};
using PFN_vkCreateInstance = VkResult (*)(const VkInstanceCreateInfo*, const void*,
                                          VkInstance*);
using PFN_vkDestroyInstance = void (*)(VkInstance, const void*);
using PFN_vkEnumeratePhysicalDevices = VkResult (*)(VkInstance, std::uint32_t*,
                                                    VkPhysicalDevice*);
using PFN_vkGetPhysicalDeviceProperties = void (*)(VkPhysicalDevice, void*);
using PFN_vkGetPhysicalDeviceQueueFamilyProperties =
    void (*)(VkPhysicalDevice, std::uint32_t*, VkQueueFamilyProperties*);

constexpr VkResult kVkSuccess = 0;
constexpr std::uint32_t kVkStructureTypeApplicationInfo = 0;
constexpr std::uint32_t kVkStructureTypeInstanceCreateInfo = 1;
constexpr std::uint32_t kVkQueueGraphicsBit = 0x1;
constexpr std::uint32_t kVkQueueComputeBit = 0x2;

std::string versionString(std::uint32_t major, std::uint32_t minor, std::uint32_t patch) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%u.%u.%u", major, minor, patch);
    return buf;
}
void splitVersion(std::uint32_t version, std::uint32_t& major, std::uint32_t& minor,
                  std::uint32_t& patch) {
    major = (version >> 22) & 0x7Fu;
    minor = (version >> 12) & 0x3FFu;
    patch = version & 0xFFFu;
}
const char* deviceTypeName(std::uint32_t type) {
    switch (type) {
        case 0: return "other";
        case 1: return "integrated GPU";
        case 2: return "discrete GPU";
        case 3: return "virtual GPU";
        case 4: return "CPU";
        default: return "unknown";
    }
}
} // namespace

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
namespace {
struct LoaderHandle {
    HMODULE handle = nullptr;
    ~LoaderHandle() { if (handle) FreeLibrary(handle); }
    void* symbol(const char* name) const {
        return handle ? reinterpret_cast<void*>(GetProcAddress(handle, name)) : nullptr;
    }
};
LoaderHandle openLoader() {
    LoaderHandle h;
    h.handle = LoadLibraryA("vulkan-1.dll");
    return h;
}
} // namespace
#else
#include <dlfcn.h>
namespace {
struct LoaderHandle {
    void* handle = nullptr;
    ~LoaderHandle() { if (handle) dlclose(handle); }
    void* symbol(const char* name) const {
        return handle ? dlsym(handle, name) : nullptr;
    }
};
LoaderHandle openLoader() {
    LoaderHandle h;
    // Android ships libvulkan.so; desktop Linux libvulkan.so.1.
    h.handle = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!h.handle) h.handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    return h;
}
} // namespace
#endif

namespace engine {

VulkanProbeResult probeVulkan() {
    VulkanProbeResult result;
    LoaderHandle loader = openLoader();
    if (!loader.handle) {
        result.status = "Vulkan loader library not found on this system "
                        "(libvulkan.so.1 / vulkan-1.dll); GPU backend unavailable";
        result.deviceStatus = "no loader, devices not enumerated";
        return result;
    }
    result.loaderFound = true;

    auto enumerateVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        loader.symbol("vkEnumerateInstanceVersion"));
    if (enumerateVersion) {
        std::uint32_t version = 0;
        if (enumerateVersion(&version) == kVkSuccess) {
            result.versionQueried = true;
            splitVersion(version, result.apiMajor, result.apiMinor, result.apiPatch);
        }
    }
    auto enumerateExtensions =
        reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
            loader.symbol("vkEnumerateInstanceExtensionProperties"));
    if (enumerateExtensions) {
        std::uint32_t count = 0;
        if (enumerateExtensions(nullptr, &count, nullptr) == kVkSuccess)
            result.instanceExtensionCount = count;
    }

    // Create a real instance and enumerate physical devices. No layers, no
    // extensions: exactly what a bare loader + installed ICDs provide.
    auto createInstance =
        reinterpret_cast<PFN_vkCreateInstance>(loader.symbol("vkCreateInstance"));
    auto destroyInstance =
        reinterpret_cast<PFN_vkDestroyInstance>(loader.symbol("vkDestroyInstance"));
    auto enumerateDevices = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(
        loader.symbol("vkEnumeratePhysicalDevices"));
    auto getProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
        loader.symbol("vkGetPhysicalDeviceProperties"));
    auto getQueueFamilies =
        reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
            loader.symbol("vkGetPhysicalDeviceQueueFamilyProperties"));

    if (!createInstance || !enumerateDevices) {
        result.deviceStatus = "loader lacks vkCreateInstance/"
                              "vkEnumeratePhysicalDevices; devices not enumerated";
    } else {
        VkApplicationInfo app{};
        app.sType = kVkStructureTypeApplicationInfo;
        app.pApplicationName = "TriForgeProbe";
        app.applicationVersion = 1;
        app.pEngineName = "TriForge";
        app.engineVersion = 1;
        // Request 1.0 so instance creation works on any loader; device
        // apiVersion fields still report what each device supports.
        app.apiVersion = (1u << 22);
        VkInstanceCreateInfo create{};
        create.sType = kVkStructureTypeInstanceCreateInfo;
        create.pApplicationInfo = &app;
        VkInstance instance = nullptr;
        VkResult createResult = createInstance(&create, nullptr, &instance);
        if (createResult != kVkSuccess || !instance) {
            char buf[160];
            std::snprintf(buf, sizeof(buf),
                          "vkCreateInstance failed with VkResult %d%s "
                          "(no ICD/driver installed?)",
                          createResult,
                          createResult == -9 ? " VK_ERROR_INCOMPATIBLE_DRIVER" : "");
            result.deviceStatus = buf;
        } else {
            result.instanceCreated = true;
            std::uint32_t deviceCount = 0;
            VkResult enumResult = enumerateDevices(instance, &deviceCount, nullptr);
            if (enumResult != kVkSuccess) {
                char buf[160];
                std::snprintf(buf, sizeof(buf),
                              "vkEnumeratePhysicalDevices failed with VkResult %d",
                              enumResult);
                result.deviceStatus = buf;
            } else if (deviceCount == 0) {
                result.deviceStatus =
                    "instance created, 0 physical devices (no Vulkan ICD/driver "
                    "visible to the loader on this machine)";
            } else {
                std::vector<VkPhysicalDevice> handles(deviceCount);
                enumResult = enumerateDevices(instance, &deviceCount, handles.data());
                if (enumResult == kVkSuccess) {
                    for (std::uint32_t i = 0; i < deviceCount; ++i) {
                        VulkanDeviceInfo info;
                        if (getProperties) {
                            // VkPhysicalDeviceProperties prefix layout:
                            // apiVersion, driverVersion, vendorID, deviceID,
                            // deviceType, deviceName[256], then UUID/limits.
                            alignas(8) unsigned char props[4096] = {};
                            getProperties(handles[i], props);
                            auto u32At = [&](std::size_t off) {
                                std::uint32_t v;
                                std::memcpy(&v, props + off, sizeof(v));
                                return v;
                            };
                            splitVersion(u32At(0), info.apiMajor, info.apiMinor,
                                         info.apiPatch);
                            info.vendorId = u32At(8);
                            info.deviceId = u32At(12);
                            info.deviceType = u32At(16);
                            info.deviceTypeName = deviceTypeName(info.deviceType);
                            char name[257] = {};
                            std::memcpy(name, props + 20, 256);
                            info.name = name;
                        }
                        if (getQueueFamilies) {
                            std::uint32_t familyCount = 0;
                            getQueueFamilies(handles[i], &familyCount, nullptr);
                            std::vector<VkQueueFamilyProperties> families(familyCount);
                            if (familyCount > 0)
                                getQueueFamilies(handles[i], &familyCount,
                                                 families.data());
                            info.queueFamilyCount = familyCount;
                            for (const auto& fam : families) {
                                info.totalQueueCount += fam.queueCount;
                                if (fam.queueFlags & kVkQueueGraphicsBit)
                                    info.hasGraphicsQueue = true;
                                if (fam.queueFlags & kVkQueueComputeBit)
                                    info.hasComputeQueue = true;
                            }
                        }
                        result.devices.push_back(info);
                    }
                    result.deviceStatus =
                        "instance created, " +
                        std::to_string(result.devices.size()) +
                        " physical device(s) enumerated";
                } else {
                    char buf[160];
                    std::snprintf(buf, sizeof(buf),
                                  "vkEnumeratePhysicalDevices (fill) failed with "
                                  "VkResult %d",
                                  enumResult);
                    result.deviceStatus = buf;
                }
            }
            if (destroyInstance) destroyInstance(instance, nullptr);
        }
    }

    if (result.versionQueried) {
        result.status = "Vulkan loader present, instance API " +
                        versionString(result.apiMajor, result.apiMinor,
                                      result.apiPatch) +
                        ", " + std::to_string(result.instanceExtensionCount) +
                        " instance extensions; " + result.deviceStatus +
                        "; rendering backend not implemented yet";
    } else {
        // Pre-1.1 loaders lack vkEnumerateInstanceVersion; presence of the
        // library is all we can honestly claim then.
        result.status = "Vulkan loader present but API version query unavailable "
                        "(pre-1.1 loader?); " +
                        result.deviceStatus +
                        "; rendering backend not implemented yet";
    }
    result.renderingAvailable = false;
    return result;
}

} // namespace engine
