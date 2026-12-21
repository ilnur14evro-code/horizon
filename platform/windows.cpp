#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#include "vulkan_renderer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <string_view>

namespace {

using horizon::LogLevel;
using Clock = std::chrono::steady_clock;
constexpr auto frameInterval = std::chrono::microseconds(16'667);
constexpr wchar_t windowClass[] = L"HorizonEngineWindow";

void log(LogLevel level, std::string_view message) noexcept {
    const char* label = level == LogLevel::error ? "error" : level == LogLevel::warning ? "warning" : "info";
    char line[1024];
    const auto size = static_cast<int>(std::min(message.size(), sizeof(line) - 25u));
    std::snprintf(line, sizeof(line), "[HORIZON %s] %.*s\n", label, size, message.data());
    OutputDebugStringA(line);
}

VkResult surface(PFN_vkGetInstanceProcAddr resolve, VkInstance instance, void* window, VkSurfaceKHR* result) {
    const auto create = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(resolve(instance, "vkCreateWin32SurfaceKHR"));
    if (!create) {
        return VK_ERROR_EXTENSION_NOT_PRESENT;
    }
    VkWin32SurfaceCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    info.hinstance = GetModuleHandleW(nullptr);
    info.hwnd = static_cast<HWND>(window);
    return create(instance, &info, nullptr, result);
}

VkExtent2D extent(void* window) noexcept {
    RECT rect{};
    if (!GetClientRect(static_cast<HWND>(window), &rect)) {
        return {};
    }
    return {static_cast<uint32_t>(std::max(0L, rect.right - rect.left)),
            static_cast<uint32_t>(std::max(0L, rect.bottom - rect.top))};
}

struct WindowState {
    horizon::Engine& engine;
    bool minimized = false;
    bool focus = true;
};

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return DefWindowProcW(window, message, wParam, lParam);
    }
    auto* state = reinterpret_cast<WindowState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!state) {
        return DefWindowProcW(window, message, wParam, lParam);
    }
    switch (message) {
    case WM_SIZE:
        state->minimized = wParam == SIZE_MINIMIZED;
        state->engine.setActive(state->focus && !state->minimized);
        if (!state->minimized) {
            state->engine.resize();
        }
        return 0;
    case WM_ACTIVATEAPP:
        state->focus = wParam != 0;
        state->engine.setActive(state->focus && !state->minimized);
        return 0;
    case WM_DPICHANGED: {
        const auto* rect = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(window, &paint);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_CLOSE:
        // Leave the HWND valid until the engine has destroyed its Vulkan surface.
        PostQuitMessage(0);
        return 0;
    case WM_DESTROY:
        state->engine.setWindow(nullptr);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

int eventLoop(horizon::Engine& engine) {
    auto nextFrame = Clock::now();
    for (;;) {
        MSG message{};
        for (unsigned count = 0; count < 64 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); ++count) {
            if (message.message == WM_QUIT) {
                return static_cast<int>(message.wParam);
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        DWORD timeout = INFINITE;
        if (engine.ready()) {
            const auto now = Clock::now();
            if (now >= nextFrame) {
                if (engine.tick() == horizon::FrameResult::stopped) {
                    return 1;
                }
                nextFrame = now + frameInterval;
            }
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(nextFrame - Clock::now()).count();
            timeout = remaining > 0 ? static_cast<DWORD>(remaining) : 0;
        }
        if (MsgWaitForMultipleObjectsEx(0, nullptr, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) {
            log(LogLevel::error, "Win32 message wait failed");
            return 1;
        }
    }
}

int run(HINSTANCE instance, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto renderer = horizon::createVulkanRenderer({VK_KHR_WIN32_SURFACE_EXTENSION_NAME, surface, extent}, log);
    horizon::Engine engine(*renderer, log);
    WindowState state{engine};

    WNDCLASSEXW description{};
    description.cbSize = sizeof(description);
    description.lpfnWndProc = windowProc;
    description.hInstance = instance;
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.lpszClassName = windowClass;
    if (!RegisterClassExW(&description)) {
        log(LogLevel::error, "RegisterClassExW failed");
        return 1;
    }

    constexpr DWORD style = WS_OVERLAPPEDWINDOW;
    RECT rect{0, 0, 1280, 720};
    if (!AdjustWindowRectExForDpi(&rect, style, FALSE, 0, GetDpiForSystem())) {
        log(LogLevel::error, "AdjustWindowRectExForDpi failed");
        return 1;
    }
    const HWND window = CreateWindowExW(0, windowClass, L"HORIZON", style, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr, instance, &state);
    if (!window) {
        log(LogLevel::error, "CreateWindowExW failed");
        return 1;
    }

    engine.setWindow(window);
    ShowWindow(window, show);
    engine.setActive(!state.minimized && state.focus);
    const int status = eventLoop(engine);
    engine.setWindow(nullptr);
    if (IsWindow(window)) {
        DestroyWindow(window);
    }
    return status;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    int status = 1;
    try {
        status = run(instance, show);
    } catch (const std::exception& error) {
        log(LogLevel::error, error.what());
    }
    if (status != 0) {
        MessageBoxW(nullptr, L"HORIZON could not start or continue rendering. Check that the GPU driver supports Vulkan 1.1.",
                    L"HORIZON Engine", MB_OK | MB_ICONERROR);
    }
    return status;
}
