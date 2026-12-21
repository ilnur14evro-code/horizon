#include "vulkan_swapchain.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace horizon::swapchain {

std::optional<VkSurfaceFormatKHR> chooseFormat(std::span<const VkSurfaceFormatKHR> formats) {
    constexpr std::array preferred{
        VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_A8B8G8R8_SRGB_PACK32,
        VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_A8B8G8R8_UNORM_PACK32
    };

    for (const auto format : preferred) {
        for (const auto& available : formats) {
            if (available.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
                && (available.format == format || available.format == VK_FORMAT_UNDEFINED)) {
                return VkSurfaceFormatKHR{format, available.colorSpace};
            }
        }
    }
    return std::nullopt;
}

VkClearValue clearColor(VkFormat format) {
    const bool srgb = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB
                      || format == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
    const auto channel = [srgb](int byte) {
        const float color = static_cast<float>(byte) / 255.0f;
        return srgb ? std::pow((color + 0.055f) / 1.055f, 2.4f) : color;
    };
    VkClearValue result{};
    result.color = {{channel(0x26), channel(0x38), channel(0x4A), 1.0f}};
    return result;
}

VkExtent2D chooseExtent(const VkSurfaceCapabilitiesKHR& caps, VkExtent2D pixels) {
    if (caps.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
        return caps.currentExtent;
    }
    return {std::clamp(pixels.width, caps.minImageExtent.width, caps.maxImageExtent.width),
            std::clamp(pixels.height, caps.minImageExtent.height, caps.maxImageExtent.height)};
}

uint32_t imageCount(const VkSurfaceCapabilitiesKHR& caps) {
    const auto preferred = std::max(caps.minImageCount, 3u);
    return caps.maxImageCount ? std::min(preferred, caps.maxImageCount) : preferred;
}

bool presentWasQueued(VkResult result) {
    return result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR
           || result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_SURFACE_LOST_KHR;
}

} // namespace horizon::swapchain
