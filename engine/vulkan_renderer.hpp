#pragma once

#include "engine.hpp"
#include "canvas.hpp"

#include <vulkan/vulkan.h>

#include <memory>

namespace horizon {

struct SurfaceHooks {
    const char* extension;
    VkResult (*create)(PFN_vkGetInstanceProcAddr resolve, VkInstance instance, void* window, VkSurfaceKHR* surface);
    VkExtent2D (*extent)(void* window) noexcept;
    void* canvasContext = nullptr;
    void (*paint)(void* context, ui::Canvas& canvas, ui::Rect viewport) = nullptr;
};

std::unique_ptr<RenderBackend> createVulkanRenderer(SurfaceHooks hooks, Log log);

} // namespace horizon
