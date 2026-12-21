#include "vulkan_swapchain.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace {

void check(bool condition) {
    if (!condition) {
        std::abort();
    }
}

} // namespace

int main() {
    namespace swapchain = horizon::swapchain;
    VkSurfaceCapabilitiesKHR caps{};
    caps.currentExtent = {1280, 720};
    auto extent = swapchain::chooseExtent(caps, {800, 600});
    check(extent.width == 1280 && extent.height == 720);
    caps.currentExtent = {0, 0};
    extent = swapchain::chooseExtent(caps, {800, 600});
    check(extent.width == 0 && extent.height == 0);
    const auto variable = std::numeric_limits<uint32_t>::max();
    caps.currentExtent = {variable, variable};
    caps.minImageExtent = {64, 64};
    caps.maxImageExtent = {1920, 1080};
    extent = swapchain::chooseExtent(caps, {32, 1400});
    check(extent.width == 64 && extent.height == 1080);

    caps.minImageCount = 2;
    check(swapchain::imageCount(caps) == 3);
    caps.maxImageCount = 2;
    check(swapchain::imageCount(caps) == 2);
    caps.minImageCount = 4;
    caps.maxImageCount = 5;
    check(swapchain::imageCount(caps) == 4);

    constexpr auto srgb = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    constexpr std::array formats{VkSurfaceFormatKHR{VK_FORMAT_R8G8B8A8_UNORM, srgb},
                                 VkSurfaceFormatKHR{VK_FORMAT_R8G8B8A8_SRGB, srgb}};
    const auto preferred = swapchain::chooseFormat(formats);
    check(preferred && preferred->format == VK_FORMAT_R8G8B8A8_SRGB);
    constexpr std::array wildcard{VkSurfaceFormatKHR{VK_FORMAT_UNDEFINED, srgb}};
    const auto fallback = swapchain::chooseFormat(wildcard);
    check(fallback && fallback->format == VK_FORMAT_B8G8R8A8_SRGB);
    constexpr std::array hdr{VkSurfaceFormatKHR{VK_FORMAT_R8G8B8A8_SRGB, VK_COLOR_SPACE_HDR10_ST2084_EXT}};
    check(!swapchain::chooseFormat(hdr));

    const auto unormClear = swapchain::clearColor(VK_FORMAT_R8G8B8A8_UNORM);
    const auto srgbClear = swapchain::clearColor(VK_FORMAT_R8G8B8A8_SRGB);
    check(std::abs(unormClear.color.float32[0] - 38.0f / 255.0f) < 1e-6f);
    check(srgbClear.color.float32[0] < unormClear.color.float32[0]);
    check(srgbClear.color.float32[3] == 1.0f);
    check(swapchain::presentWasQueued(VK_SUCCESS));
    check(swapchain::presentWasQueued(VK_SUBOPTIMAL_KHR));
    check(swapchain::presentWasQueued(VK_ERROR_OUT_OF_DATE_KHR));
    check(swapchain::presentWasQueued(VK_ERROR_SURFACE_LOST_KHR));
    check(!swapchain::presentWasQueued(VK_ERROR_OUT_OF_HOST_MEMORY));
    check(!swapchain::presentWasQueued(VK_ERROR_DEVICE_LOST));
}
