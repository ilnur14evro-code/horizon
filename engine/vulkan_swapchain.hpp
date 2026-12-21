#pragma once

#include <vulkan/vulkan.h>

#include <optional>
#include <span>

namespace horizon::swapchain {

std::optional<VkSurfaceFormatKHR> chooseFormat(std::span<const VkSurfaceFormatKHR> formats);
VkClearValue clearColor(VkFormat format);
VkExtent2D chooseExtent(const VkSurfaceCapabilitiesKHR& caps, VkExtent2D pixels);
uint32_t imageCount(const VkSurfaceCapabilitiesKHR& caps);
bool presentWasQueued(VkResult result);

} // namespace horizon::swapchain
