#include "vulkan_renderer.hpp"
#include "vulkan_swapchain.hpp"
#include "horizon_version.h"
#include "canvas.hpp"
#include "ui_text.hpp"
#include "canvas_shaders.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace horizon {
namespace {

using Clock = std::chrono::steady_clock;
constexpr unsigned frameCount = 2;

class VulkanError : public std::runtime_error {
public:
    VulkanError(VkResult result, const char* operation)
        : std::runtime_error(std::string(operation) + " failed (VkResult "
                             + std::to_string(result) + ")"), result(result) {}
    VkResult result;
};

void check(VkResult result, const char* operation) {
    if (result != VK_SUCCESS) {
        throw VulkanError(result, operation);
    }
}

template<class T>
T require(PFN_vkVoidFunction function, const char* name) {
    if (!function) {
        throw std::runtime_error(std::string("Vulkan function unavailable: ") + name);
    }
    return reinterpret_cast<T>(function);
}

template<class T>
T info(VkStructureType type) {
    T value{};
    value.sType = type;
    return value;
}

template<class T, class Query>
std::vector<T> enumerate(Query query, const char* operation) {
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        uint32_t count = 0;
        check(query(&count, nullptr), operation);
        if (!count) {
            return {};
        }
        std::vector<T> values(count);
        const VkResult result = query(&count, values.data());
        if (result == VK_INCOMPLETE) {
            continue;
        }
        check(result, operation);
        values.resize(count);
        return values;
    }
    throw std::runtime_error(std::string("Unstable Vulkan enumeration: ") + operation);
}

bool supports(const std::vector<VkExtensionProperties>& extensions, const char* name) {
    return std::any_of(extensions.begin(), extensions.end(), [name](const auto& extension) {
        return std::strcmp(extension.extensionName, name) == 0;
    });
}

class Library {
public:
    ~Library() {
        if (handle_) {
#ifdef _WIN32
            FreeLibrary(handle_);
#else
            dlclose(handle_);
#endif
        }
    }

    PFN_vkGetInstanceProcAddr open() {
#ifdef _WIN32
        handle_ = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto resolve = handle_ ? GetProcAddress(handle_, "vkGetInstanceProcAddr") : nullptr;
#else
        handle_ = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
        auto resolve = handle_ ? dlsym(handle_, "vkGetInstanceProcAddr") : nullptr;
#endif
        if (!resolve) {
            throw std::runtime_error("Vulkan loader unavailable. HORIZON requires a Vulkan 1.1 driver.");
        }
#ifdef _WIN32
        static_assert(sizeof(resolve) == sizeof(PFN_vkGetInstanceProcAddr));
        PFN_vkGetInstanceProcAddr function{};
        std::memcpy(&function, &resolve, sizeof(function));
        return function;
#else
        return reinterpret_cast<PFN_vkGetInstanceProcAddr>(resolve);
#endif
    }

private:
#ifdef _WIN32
    HMODULE handle_ = nullptr;
#else
    void* handle_ = nullptr;
#endif
};

#define HORIZON_INSTANCE_FUNCTIONS(F) \
    F(vkDestroyInstance) F(vkGetDeviceProcAddr) F(vkDestroySurfaceKHR) \
    F(vkEnumeratePhysicalDevices) F(vkGetPhysicalDeviceProperties) F(vkGetPhysicalDeviceFeatures2) \
    F(vkEnumerateDeviceExtensionProperties) F(vkGetPhysicalDeviceQueueFamilyProperties) \
    F(vkGetPhysicalDeviceSurfaceSupportKHR) F(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
    F(vkGetPhysicalDeviceSurfaceFormatsKHR) F(vkCreateDevice) F(vkGetPhysicalDeviceMemoryProperties)

#define HORIZON_DEVICE_FUNCTIONS(F) \
    F(vkDestroyDevice) F(vkDeviceWaitIdle) F(vkGetDeviceQueue) F(vkCreateSwapchainKHR) \
    F(vkDestroySwapchainKHR) F(vkGetSwapchainImagesKHR) F(vkAcquireNextImageKHR) \
    F(vkCreateImageView) F(vkDestroyImageView) F(vkCreateRenderPass) F(vkDestroyRenderPass) \
    F(vkCreateFramebuffer) F(vkDestroyFramebuffer) F(vkCreateCommandPool) F(vkDestroyCommandPool) \
    F(vkAllocateCommandBuffers) F(vkResetCommandBuffer) F(vkBeginCommandBuffer) F(vkEndCommandBuffer) \
    F(vkCmdBeginRenderPass) F(vkCmdEndRenderPass) F(vkCreateSemaphore) F(vkDestroySemaphore) \
    F(vkCreateFence) F(vkDestroyFence) F(vkGetFenceStatus) F(vkWaitForFences) F(vkResetFences) \
    F(vkQueueSubmit) F(vkQueuePresentKHR) \
    F(vkCreateBuffer) F(vkDestroyBuffer) F(vkGetBufferMemoryRequirements) F(vkAllocateMemory) \
    F(vkFreeMemory) F(vkBindBufferMemory) F(vkMapMemory) F(vkUnmapMemory) \
    F(vkCreateImage) F(vkDestroyImage) F(vkGetImageMemoryRequirements) F(vkBindImageMemory) \
    F(vkCreateSampler) F(vkDestroySampler) F(vkCreateDescriptorSetLayout) F(vkDestroyDescriptorSetLayout) \
    F(vkCreatePipelineLayout) F(vkDestroyPipelineLayout) F(vkCreateDescriptorPool) F(vkDestroyDescriptorPool) \
    F(vkAllocateDescriptorSets) F(vkUpdateDescriptorSets) F(vkCreateShaderModule) F(vkDestroyShaderModule) \
    F(vkCreateGraphicsPipelines) F(vkDestroyPipeline) F(vkCmdPipelineBarrier) F(vkCmdCopyBufferToImage) \
    F(vkCmdBindPipeline) F(vkCmdSetViewport) F(vkCmdSetScissor) F(vkCmdBindVertexBuffers) \
    F(vkCmdBindDescriptorSets) F(vkCmdDraw)

struct InstanceFunctions {
#define DECLARE(name) PFN_##name name = nullptr;
    HORIZON_INSTANCE_FUNCTIONS(DECLARE)
#undef DECLARE
};

struct DeviceFunctions {
#define DECLARE(name) PFN_##name name = nullptr;
    HORIZON_DEVICE_FUNCTIONS(DECLARE)
#undef DECLARE
};

struct Queues {
    uint32_t graphics;
    uint32_t present;
};

struct DeviceCandidate {
    VkPhysicalDevice physical;
    VkPhysicalDeviceProperties properties;
    Queues queues;
    bool presentFences;
    int score;
};

struct CanvasBuffer {
    VkBuffer handle = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
};

struct Frame {
    CanvasBuffer vertices;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkSemaphore available = VK_NULL_HANDLE;
    VkFence completed = VK_NULL_HANDLE;
    VkFence presented = VK_NULL_HANDLE;
    bool submitPending = false;
    bool presentPending = false;
};

struct SwapImage {
    VkImageView view = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkSemaphore readyToPresent = VK_NULL_HANDLE;
};

class VulkanRenderer final : public RenderBackend {
public:
    VulkanRenderer(SurfaceHooks hooks, Log log) : hooks_(hooks), log_(log) {}
    ~VulkanRenderer() override;

    void setWindow(void* window) noexcept override;
    void resize() noexcept override;
    FrameResult draw() override;

private:
    void createInstance();
    void createDevice();
    std::optional<Queues> findQueues(VkPhysicalDevice device);
    std::optional<DeviceCandidate> examine(VkPhysicalDevice device);
    std::vector<VkSurfaceFormatKHR> formats(VkPhysicalDevice device);
    void createFrameResources();
    bool createSwapchain(VkExtent2D pixels);
    void createRenderPass(VkFormat format);
    void record(Frame& frame, const SwapImage& image);
    FrameResult renderFrame();
    VkResult waitForSwapchain() noexcept;
    void destroySwapchain() noexcept;
    void detach() noexcept;
    uint32_t memoryType(uint32_t bits, VkMemoryPropertyFlags flags) const;
    void createCanvasBuffer(CanvasBuffer& buffer, VkDeviceSize size, VkBufferUsageFlags usage);
    void destroyCanvasBuffer(CanvasBuffer& buffer) noexcept;
    void createCanvasResources();
    void createCanvasPipeline(VkFormat format);
    void uploadCanvasAtlas(VkCommandBuffer commands);
    void recordCanvas(Frame& frame);
    void destroyCanvasResources() noexcept;

    ui::Canvas canvas_;
    CanvasBuffer atlasUpload_;
    VkImage atlas_ = VK_NULL_HANDLE;
    VkDeviceMemory atlasMemory_ = VK_NULL_HANDLE;
    VkImageView atlasView_ = VK_NULL_HANDLE;
    VkSampler atlasSampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout canvasSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool canvasPool_ = VK_NULL_HANDLE;
    VkDescriptorSet canvasSet_ = VK_NULL_HANDLE;
    VkPipelineLayout canvasLayout_ = VK_NULL_HANDLE;
    VkPipeline canvasPipeline_ = VK_NULL_HANDLE;
    VkDeviceSize canvasAllocationBytes_ = 0;
    uint64_t canvasFrames_ = 0;
    bool atlasUploaded_ = false;

    SurfaceHooks hooks_;
    Log log_;
    Library library_;
    PFN_vkGetInstanceProcAddr resolve_ = nullptr;
    InstanceFunctions inst_;
    DeviceFunctions dev_;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    PFN_vkDestroyDebugUtilsMessengerEXT destroyMessenger_ = nullptr;
    bool surfaceMaintenance_ = false;
    bool presentFences_ = false;

    void* window_ = nullptr;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    Queues families_{};
    VkQueue graphics_ = VK_NULL_HANDLE;
    VkQueue present_ = VK_NULL_HANDLE;
    VkCommandPool pool_ = VK_NULL_HANDLE;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkExtent2D extent_{};
    VkClearValue clear_{};
    std::vector<SwapImage> images_;
    std::array<Frame, frameCount> frames_{};
    unsigned frameIndex_ = 0;
    bool recreate_ = true;
    bool suboptimalSeen_ = false;
    Clock::time_point retryAfter_{};
};

VKAPI_ATTR VkBool32 VKAPI_CALL validationMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void* context) {
    const auto log = *static_cast<const Log*>(context);
    log(severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? LogLevel::error : LogLevel::warning,
        data->pMessage);
    return VK_FALSE;
}

void VulkanRenderer::createInstance() {
    resolve_ = library_.open();
    const auto version = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        resolve_(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
    uint32_t api = VK_API_VERSION_1_0;
    if (version) {
        check(version(&api), "vkEnumerateInstanceVersion");
    }
    if (api < VK_API_VERSION_1_1) {
        throw std::runtime_error("Vulkan 1.1 loader required");
    }

    const auto enumerateExtensions = require<PFN_vkEnumerateInstanceExtensionProperties>(
        resolve_(VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties"), "vkEnumerateInstanceExtensionProperties");
    const auto available = enumerate<VkExtensionProperties>([&](uint32_t* count, VkExtensionProperties* values) {
        return enumerateExtensions(nullptr, count, values);
    }, "Enumerate Vulkan instance extensions");
    if (!supports(available, VK_KHR_SURFACE_EXTENSION_NAME) || !supports(available, hooks_.extension)) {
        throw std::runtime_error("Vulkan platform surface extensions unavailable");
    }
    std::vector<const char*> extensions{VK_KHR_SURFACE_EXTENSION_NAME, hooks_.extension};
    surfaceMaintenance_ = supports(available, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME)
                          && supports(available, VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
    if (surfaceMaintenance_) {
        extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
        extensions.push_back(VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
    }

    constexpr const char* validationName = "VK_LAYER_KHRONOS_validation";
    bool validation = false;
    bool debugMessages = false;
#ifdef HORIZON_VULKAN_VALIDATION
    const auto enumerateLayers = require<PFN_vkEnumerateInstanceLayerProperties>(
        resolve_(VK_NULL_HANDLE, "vkEnumerateInstanceLayerProperties"), "vkEnumerateInstanceLayerProperties");
    const auto layers = enumerate<VkLayerProperties>(enumerateLayers, "Enumerate Vulkan instance layers");
    validation = std::any_of(layers.begin(), layers.end(), [](const auto& entry) {
        return std::strcmp(entry.layerName, validationName) == 0;
    });
    debugMessages = validation && supports(available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (debugMessages) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
#endif

    auto application = info<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    application.pApplicationName = "HORIZON";
    application.applicationVersion = VK_MAKE_API_VERSION(0, HORIZON_VERSION_MAJOR, HORIZON_VERSION_MINOR, HORIZON_VERSION_PATCH);
    application.pEngineName = "HORIZON Engine";
    application.engineVersion = application.applicationVersion;
    application.apiVersion = VK_API_VERSION_1_1;

    auto debug = info<VkDebugUtilsMessengerCreateInfoEXT>(VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT);
    debug.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    debug.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
                        | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    debug.pfnUserCallback = validationMessage;
    debug.pUserData = &log_;

    auto create = info<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    create.pNext = debugMessages ? &debug : nullptr;
    create.pApplicationInfo = &application;
    create.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    create.ppEnabledExtensionNames = extensions.data();
    create.enabledLayerCount = validation ? 1u : 0u;
    create.ppEnabledLayerNames = validation ? &validationName : nullptr;
    const auto createInstance = require<PFN_vkCreateInstance>(resolve_(VK_NULL_HANDLE, "vkCreateInstance"), "vkCreateInstance");
    check(createInstance(&create, nullptr, &instance_), "vkCreateInstance");

#define LOAD(name) inst_.name = require<PFN_##name>(resolve_(instance_, #name), #name);
    HORIZON_INSTANCE_FUNCTIONS(LOAD)
#undef LOAD

    if (debugMessages) {
        const auto makeMessenger = require<PFN_vkCreateDebugUtilsMessengerEXT>(
            resolve_(instance_, "vkCreateDebugUtilsMessengerEXT"), "vkCreateDebugUtilsMessengerEXT");
        destroyMessenger_ = require<PFN_vkDestroyDebugUtilsMessengerEXT>(
            resolve_(instance_, "vkDestroyDebugUtilsMessengerEXT"), "vkDestroyDebugUtilsMessengerEXT");
        check(makeMessenger(instance_, &debug, nullptr, &messenger_), "vkCreateDebugUtilsMessengerEXT");
    }
    log_(LogLevel::info, validation ? "Vulkan 1.1 with validation" : "Vulkan 1.1, validation layer not enabled");
}

std::vector<VkSurfaceFormatKHR> VulkanRenderer::formats(VkPhysicalDevice device) {
    return enumerate<VkSurfaceFormatKHR>([&](uint32_t* count, VkSurfaceFormatKHR* values) {
        return inst_.vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface_, count, values);
    }, "Enumerate Vulkan surface formats");
}

std::optional<Queues> VulkanRenderer::findQueues(VkPhysicalDevice device) {
    uint32_t count = 0;
    inst_.vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
    std::vector<VkQueueFamilyProperties> properties(count);
    inst_.vkGetPhysicalDeviceQueueFamilyProperties(device, &count, properties.data());
    std::optional<uint32_t> graphics;
    std::optional<uint32_t> presentation;
    for (uint32_t family = 0; family < count; ++family) {
        if (!properties[family].queueCount) {
            continue;
        }
        VkBool32 present = VK_FALSE;
        check(inst_.vkGetPhysicalDeviceSurfaceSupportKHR(device, family, surface_, &present),
              "vkGetPhysicalDeviceSurfaceSupportKHR");
        if (properties[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            if (present) {
                return Queues{family, family};
            }
            if (!graphics) {
                graphics = family;
            }
        }
        if (present && !presentation) {
            presentation = family;
        }
    }
    if (graphics && presentation) {
        return Queues{*graphics, *presentation};
    }
    return std::nullopt;
}

std::optional<DeviceCandidate> VulkanRenderer::examine(VkPhysicalDevice device) {
    VkPhysicalDeviceProperties properties{};
    inst_.vkGetPhysicalDeviceProperties(device, &properties);
    if (properties.apiVersion < VK_API_VERSION_1_1) {
        return std::nullopt;
    }
    const auto extensions = enumerate<VkExtensionProperties>([&](uint32_t* count, VkExtensionProperties* values) {
        return inst_.vkEnumerateDeviceExtensionProperties(device, nullptr, count, values);
    }, "Enumerate Vulkan device extensions");
    if (!supports(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
        return std::nullopt;
    }
    const auto queues = findQueues(device);
    if (!queues || !swapchain::chooseFormat(formats(device))) {
        return std::nullopt;
    }
    VkSurfaceCapabilitiesKHR caps{};
    check(inst_.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, surface_, &caps),
          "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) {
        return std::nullopt;
    }

    auto maintenance = info<VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT);
    if (surfaceMaintenance_ && supports(extensions, VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME)) {
        auto features = info<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
        features.pNext = &maintenance;
        inst_.vkGetPhysicalDeviceFeatures2(device, &features);
    }

    const int score = (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 100 : 0)
                      + (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 50 : 0)
                      + (queues->graphics == queues->present ? 10 : 0);
    return DeviceCandidate{device, properties, *queues, maintenance.swapchainMaintenance1 != VK_FALSE, score};
}

void VulkanRenderer::createDevice() {
    const auto devices = enumerate<VkPhysicalDevice>([&](uint32_t* count, VkPhysicalDevice* values) {
        return inst_.vkEnumeratePhysicalDevices(instance_, count, values);
    }, "Enumerate Vulkan devices");
    std::optional<DeviceCandidate> best;
    for (auto physical : devices) {
        const auto candidate = examine(physical);
        if (candidate && (!best || candidate->score > best->score)) {
            best = candidate;
        }
    }
    if (!best) {
        throw std::runtime_error("No Vulkan 1.1 device supports graphics and SDR presentation for this window");
    }
    physicalDevice_ = best->physical;
    families_ = best->queues;
    presentFences_ = best->presentFences;

    constexpr float priority = 1.0f;
    std::array<VkDeviceQueueCreateInfo, 2> queues{};
    for (auto& queue : queues) {
        queue = info<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        queue.queueCount = 1;
        queue.pQueuePriorities = &priority;
    }
    queues[0].queueFamilyIndex = families_.graphics;
    queues[1].queueFamilyIndex = families_.present;

    const std::array extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME};
    auto maintenance = info<VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT>(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT);
    maintenance.swapchainMaintenance1 = presentFences_ ? VK_TRUE : VK_FALSE;
    auto create = info<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    create.pNext = presentFences_ ? &maintenance : nullptr;
    create.queueCreateInfoCount = families_.graphics == families_.present ? 1u : 2u;
    create.pQueueCreateInfos = queues.data();
    create.enabledExtensionCount = presentFences_ ? 2u : 1u;
    create.ppEnabledExtensionNames = extensions.data();
    check(inst_.vkCreateDevice(physicalDevice_, &create, nullptr, &device_), "vkCreateDevice");

#define LOAD(name) dev_.name = require<PFN_##name>(inst_.vkGetDeviceProcAddr(device_, #name), #name);
    HORIZON_DEVICE_FUNCTIONS(LOAD)
#undef LOAD

    dev_.vkGetDeviceQueue(device_, families_.graphics, 0, &graphics_);
    dev_.vkGetDeviceQueue(device_, families_.present, 0, &present_);
    createFrameResources();
    createCanvasResources();
    log_(LogLevel::info, best->properties.deviceName);
    log_(LogLevel::info, presentFences_ ? "Swapchain retirement uses present fences"
                                        : "Swapchain retirement uses Vulkan 1.1 baseline");
}

void VulkanRenderer::createFrameResources() {
    auto pool = info<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = families_.graphics;
    check(dev_.vkCreateCommandPool(device_, &pool, nullptr, &pool_), "vkCreateCommandPool");

    std::array<VkCommandBuffer, frameCount> commands{};
    auto allocate = info<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    allocate.commandPool = pool_;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = frameCount;
    check(dev_.vkAllocateCommandBuffers(device_, &allocate, commands.data()), "vkAllocateCommandBuffers");

    const auto semaphore = info<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    auto fence = info<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    for (unsigned i = 0; i < frameCount; ++i) {
        Frame& frame = frames_[i];
        frame.commands = commands[i];
        check(dev_.vkCreateSemaphore(device_, &semaphore, nullptr, &frame.available), "Create acquire semaphore");
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        check(dev_.vkCreateFence(device_, &fence, nullptr, &frame.completed), "Create submit fence");
        if (presentFences_) {
            fence.flags = 0;
            check(dev_.vkCreateFence(device_, &fence, nullptr, &frame.presented), "Create present fence");
        }
    }
}

bool VulkanRenderer::createSwapchain(VkExtent2D pixels) {
    VkSurfaceCapabilitiesKHR caps{};
    check(inst_.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice_, surface_, &caps),
          "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    const auto extent = swapchain::chooseExtent(caps, pixels);
    if (!extent.width || !extent.height) {
        return false;
    }
    const auto format = swapchain::chooseFormat(formats(physicalDevice_));
    if (!format || !(caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) {
        throw std::runtime_error("Surface no longer supports an SDR color attachment");
    }

    constexpr std::array alphaModes{VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                                    VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR};
    const auto alpha = std::find_if(alphaModes.begin(), alphaModes.end(), [&](auto mode) {
        return (caps.supportedCompositeAlpha & mode) != 0;
    });
    if (alpha == alphaModes.end()) {
        throw std::runtime_error("No supported Vulkan surface alpha mode");
    }

    const std::array families{families_.graphics, families_.present};
    auto create = info<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
    create.surface = surface_;
    create.minImageCount = swapchain::imageCount(caps);
    create.imageFormat = format->format;
    create.imageColorSpace = format->colorSpace;
    create.imageExtent = extent;
    create.imageArrayLayers = 1;
    create.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    create.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (families_.graphics != families_.present) {
        create.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        create.queueFamilyIndexCount = static_cast<uint32_t>(families.size());
        create.pQueueFamilyIndices = families.data();
    }
    create.preTransform = caps.currentTransform;
    create.compositeAlpha = *alpha;
    create.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    create.clipped = VK_TRUE;
    create.oldSwapchain = swapchain_;
    if (swapchain_) {
        check(waitForSwapchain(), "Wait for Vulkan swapchain");
    }
    VkSwapchainKHR replacement = VK_NULL_HANDLE;
    const auto creation = dev_.vkCreateSwapchainKHR(device_, &create, nullptr, &replacement);
    // Vulkan retires oldSwapchain even if creating its replacement fails.
    destroySwapchain();
    check(creation, "vkCreateSwapchainKHR");
    swapchain_ = replacement;

    const auto images = enumerate<VkImage>([&](uint32_t* count, VkImage* values) {
        return dev_.vkGetSwapchainImagesKHR(device_, swapchain_, count, values);
    }, "Enumerate Vulkan swapchain images");
    if (images.empty()) {
        throw std::runtime_error("Vulkan swapchain has no images");
    }
    extent_ = extent;
    clear_ = swapchain::clearColor(format->format);
    createRenderPass(format->format);
    createCanvasPipeline(format->format);
    images_.resize(images.size());

    const auto semaphore = info<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    for (std::size_t i = 0; i < images.size(); ++i) {
        SwapImage& image = images_[i];
        auto view = info<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
        view.image = images[i];
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format->format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        check(dev_.vkCreateImageView(device_, &view, nullptr, &image.view), "vkCreateImageView");

        auto framebuffer = info<VkFramebufferCreateInfo>(VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO);
        framebuffer.renderPass = renderPass_;
        framebuffer.attachmentCount = 1;
        framebuffer.pAttachments = &image.view;
        framebuffer.width = extent.width;
        framebuffer.height = extent.height;
        framebuffer.layers = 1;
        check(dev_.vkCreateFramebuffer(device_, &framebuffer, nullptr, &image.framebuffer), "vkCreateFramebuffer");
        check(dev_.vkCreateSemaphore(device_, &semaphore, nullptr, &image.readyToPresent), "Create image present semaphore");
    }
    recreate_ = false;
    log_(LogLevel::info, "Vulkan swapchain ready");
    return true;
}

void VulkanRenderer::createRenderPass(VkFormat format) {
    VkAttachmentDescription color{};
    color.format = format;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    const VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &reference;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    auto render = info<VkRenderPassCreateInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO);
    render.attachmentCount = 1;
    render.pAttachments = &color;
    render.subpassCount = 1;
    render.pSubpasses = &subpass;
    render.dependencyCount = 1;
    render.pDependencies = &dependency;
    check(dev_.vkCreateRenderPass(device_, &render, nullptr, &renderPass_), "vkCreateRenderPass");
}

void VulkanRenderer::record(Frame& frame, const SwapImage& image) {
    check(dev_.vkResetCommandBuffer(frame.commands, 0), "vkResetCommandBuffer");
    auto begin = info<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(dev_.vkBeginCommandBuffer(frame.commands, &begin), "vkBeginCommandBuffer");

    if (!atlasUploaded_) {
        uploadCanvasAtlas(frame.commands);
    }

    auto pass = info<VkRenderPassBeginInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO);
    pass.renderPass = renderPass_;
    pass.framebuffer = image.framebuffer;
    pass.renderArea.extent = extent_;
    pass.clearValueCount = 1;
    pass.pClearValues = &clear_;
    dev_.vkCmdBeginRenderPass(frame.commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
    recordCanvas(frame);
    dev_.vkCmdEndRenderPass(frame.commands);
    check(dev_.vkEndCommandBuffer(frame.commands), "vkEndCommandBuffer");
}

FrameResult VulkanRenderer::renderFrame() {
    Frame& frame = frames_[frameIndex_];
    const VkResult completion = dev_.vkGetFenceStatus(device_, frame.completed);
    if (completion == VK_NOT_READY) {
        return FrameResult::skipped;
    }
    check(completion, "Check submit fence");
    frame.submitPending = false;
    if (frame.presentPending) {
        const VkResult presentation = dev_.vkGetFenceStatus(device_, frame.presented);
        if (presentation == VK_NOT_READY) {
            return FrameResult::skipped;
        }
        check(presentation, "Check present fence");
        frame.presentPending = false;
    }

    uint32_t index = 0;
    const VkResult acquire = dev_.vkAcquireNextImageKHR(device_, swapchain_, 0, frame.available, VK_NULL_HANDLE, &index);
    if (acquire == VK_NOT_READY || acquire == VK_TIMEOUT) {
        return FrameResult::skipped;
    }
    if (acquire != VK_SUBOPTIMAL_KHR) {
        check(acquire, "vkAcquireNextImageKHR");
    }

    const SwapImage& image = images_[index];
    record(frame, image);
    const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    auto submit = info<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &frame.available;
    submit.pWaitDstStageMask = &stage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &frame.commands;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &image.readyToPresent;
    check(dev_.vkResetFences(device_, 1, &frame.completed), "Reset submit fence");
    check(dev_.vkQueueSubmit(graphics_, 1, &submit, frame.completed), "vkQueueSubmit");
    frame.submitPending = true;
    atlasUploaded_ = true;

    auto fence = info<VkSwapchainPresentFenceInfoEXT>(VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT);
    fence.swapchainCount = 1;
    fence.pFences = &frame.presented;
    if (presentFences_) {
        check(dev_.vkResetFences(device_, 1, &frame.presented), "Reset present fence");
    }
    auto present = info<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
    present.pNext = presentFences_ ? &fence : nullptr;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &image.readyToPresent;
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain_;
    present.pImageIndices = &index;
    const VkResult result = dev_.vkQueuePresentKHR(present_, &present);
    frame.presentPending = presentFences_ && swapchain::presentWasQueued(result);
    frameIndex_ = (frameIndex_ + 1) % frameCount;
    if (result != VK_SUBOPTIMAL_KHR) {
        check(result, "vkQueuePresentKHR");
    }
    const bool suboptimal = acquire == VK_SUBOPTIMAL_KHR || result == VK_SUBOPTIMAL_KHR;
    if (suboptimal && !suboptimalSeen_) {
        recreate_ = true;
    }
    suboptimalSeen_ = suboptimal;
    return FrameResult::submitted;
}

FrameResult VulkanRenderer::draw() {
    if (Clock::now() < retryAfter_) {
        return FrameResult::skipped;
    }
    const VkExtent2D extent = hooks_.extent(window_);
    if (!extent.width || !extent.height) {
        return FrameResult::skipped;
    }
    try {
        if (!instance_) {
            createInstance();
        }
        if (!surface_) {
            check(hooks_.create(resolve_, instance_, window_, &surface_), "Create Vulkan platform surface");
        }
        if (!device_) {
            createDevice();
        }
        if (recreate_ && !createSwapchain(extent)) {
            retryAfter_ = Clock::now() + std::chrono::milliseconds(100);
            return FrameResult::skipped;
        }
        return renderFrame();
    } catch (const VulkanError& error) {
        if (error.result == VK_ERROR_OUT_OF_DATE_KHR) {
            recreate_ = true;
        } else if (error.result == VK_ERROR_SURFACE_LOST_KHR) {
            log_(LogLevel::warning, "Vulkan surface lost, retrying");
            detach();
        } else {
            throw;
        }
        retryAfter_ = Clock::now() + std::chrono::milliseconds(100);
        return FrameResult::skipped;
    }
}

void VulkanRenderer::resize() noexcept {
    recreate_ = true;
    suboptimalSeen_ = false;
    retryAfter_ = {};
}

void VulkanRenderer::setWindow(void* window) noexcept {
    detach();
    window_ = window;
    resize();
}

VkResult VulkanRenderer::waitForSwapchain() noexcept {
    if (!presentFences_) {
        // Vulkan 1.1 baseline has no fence for present completion.
        return dev_.vkDeviceWaitIdle(device_);
    }

    std::array<VkFence, 2 * frameCount> pending{};
    uint32_t count = 0;
    for (const auto& frame : frames_) {
        if (frame.submitPending) {
            pending[count++] = frame.completed;
        }
        if (frame.presentPending) {
            pending[count++] = frame.presented;
        }
    }
    if (count != 0) {
        const auto result = dev_.vkWaitForFences(device_, count, pending.data(), VK_TRUE, UINT64_MAX);
        if (result != VK_SUCCESS) {
            return result;
        }
    }
    for (auto& frame : frames_) {
        frame.submitPending = false;
        frame.presentPending = false;
    }
    return VK_SUCCESS;
}

void VulkanRenderer::destroySwapchain() noexcept {
    if (!swapchain_) {
        return;
    }
    for (const auto& image : images_) {
        dev_.vkDestroySemaphore(device_, image.readyToPresent, nullptr);
        dev_.vkDestroyFramebuffer(device_, image.framebuffer, nullptr);
        dev_.vkDestroyImageView(device_, image.view, nullptr);
    }
    images_.clear();
    if (canvasPipeline_) {
        dev_.vkDestroyPipeline(device_, canvasPipeline_, nullptr);
        canvasPipeline_ = VK_NULL_HANDLE;
    }
    dev_.vkDestroyRenderPass(device_, renderPass_, nullptr);
    dev_.vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    renderPass_ = VK_NULL_HANDLE;
    swapchain_ = VK_NULL_HANDLE;
}

void VulkanRenderer::detach() noexcept {
    if (device_) {
        if (swapchain_ && waitForSwapchain() != VK_SUCCESS) {
            log_(LogLevel::warning, "Vulkan swapchain wait failed during teardown");
        }
        destroySwapchain();
        destroyCanvasResources();
        for (auto& frame : frames_) {
            if (frame.presented) {
                dev_.vkDestroyFence(device_, frame.presented, nullptr);
            }
            if (frame.completed) {
                dev_.vkDestroyFence(device_, frame.completed, nullptr);
            }
            if (frame.available) {
                dev_.vkDestroySemaphore(device_, frame.available, nullptr);
            }
            frame = {};
        }
        if (pool_) {
            dev_.vkDestroyCommandPool(device_, pool_, nullptr);
            pool_ = VK_NULL_HANDLE;
        }
        if (dev_.vkDestroyDevice) {
            dev_.vkDestroyDevice(device_, nullptr);
        }
        device_ = VK_NULL_HANDLE;
        frameIndex_ = 0;
    }
    if (surface_) {
        inst_.vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }
    recreate_ = true;
}

#include "vulkan_canvas.inc"

VulkanRenderer::~VulkanRenderer() {
    detach();
    if (messenger_) {
        destroyMessenger_(instance_, messenger_, nullptr);
    }
    if (instance_ && inst_.vkDestroyInstance) {
        inst_.vkDestroyInstance(instance_, nullptr);
    }
}

} // namespace

std::unique_ptr<RenderBackend> createVulkanRenderer(SurfaceHooks hooks, Log log) {
    return std::make_unique<VulkanRenderer>(hooks, log);
}

} // namespace horizon
