#define VK_USE_PLATFORM_ANDROID_KHR
#include "vulkan_renderer.hpp"

#include <android/choreographer.h>
#include <android/input.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>

#include <algorithm>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace {

using horizon::LogLevel;

void log(LogLevel level, std::string_view message) noexcept {
    const int priority = level == LogLevel::error ? ANDROID_LOG_ERROR
                         : level == LogLevel::warning ? ANDROID_LOG_WARN : ANDROID_LOG_INFO;
    const auto length = static_cast<int>(std::min(message.size(), static_cast<std::size_t>(INT_MAX)));
    __android_log_print(priority, "HORIZON", "%.*s", length, message.data());
}

VkResult surface(PFN_vkGetInstanceProcAddr resolve, VkInstance instance, void* window, VkSurfaceKHR* result) {
    const auto create = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(resolve(instance, "vkCreateAndroidSurfaceKHR"));
    if (!create) {
        return VK_ERROR_EXTENSION_NOT_PRESENT;
    }
    VkAndroidSurfaceCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
    info.window = static_cast<ANativeWindow*>(window);
    return create(instance, &info, nullptr, result);
}

VkExtent2D extent(void* window) noexcept {
    auto* nativeWindow = static_cast<ANativeWindow*>(window);
    return {static_cast<uint32_t>(std::max(0, ANativeWindow_getWidth(nativeWindow))),
            static_cast<uint32_t>(std::max(0, ANativeWindow_getHeight(nativeWindow)))};
}

int handleInput(int, int, void* context) {
    auto* queue = static_cast<AInputQueue*>(context);
    AInputEvent* event = nullptr;
    while (AInputQueue_getEvent(queue, &event) >= 0) {
        if (!AInputQueue_preDispatchEvent(queue, event)) {
            // Leave all keys, including Back, to the standard Activity dispatch.
            AInputQueue_finishEvent(queue, event, 0);
        }
    }
    return 1;
}

class AndroidApp {
public:
    explicit AndroidApp(ANativeActivity* activity) : activity_(activity), worker_([this] { run(); }) {}

    ~AndroidApp() {
        {
            const std::lock_guard lock(mutex_);
            state_.stop = true;
            wake();
        }
        worker_.join();
    }

    void active(bool active) {
        std::unique_lock lock(mutex_);
        state_.active = active;
        const auto revision = change();
        if (!active) {
            acknowledged_.wait(lock, [&] { return applied_ >= revision || workerExited_; });
        }
    }

    void windowCreated(ANativeWindow* window) {
        const std::lock_guard lock(mutex_);
        state_.window = window;
        change();
    }

    void windowResized(ANativeWindow* window) {
        const std::lock_guard lock(mutex_);
        if (state_.window == window) {
            ++state_.resize;
            change();
        }
    }

    void windowDestroyed(ANativeWindow* window) {
        std::unique_lock lock(mutex_);
        if (state_.window == window) {
            state_.window = nullptr;
            const auto revision = change();
            // The window must no longer be in use when this callback returns.
            acknowledged_.wait(lock, [&] { return applied_ >= revision || workerExited_; });
        }
    }

private:
    struct State {
        ANativeWindow* window = nullptr;
        bool active = false;
        bool stop = false;
        uint64_t revision = 0;
        uint64_t resize = 0;
    };

    static void frame(int64_t, void* context) {
        auto& self = *static_cast<AndroidApp*>(context);
        self.callbackPending_ = false;
        self.frameDue_ = true;
    }

    void wake() {
        if (looper_) {
            ALooper_wake(looper_);
        }
    }

    uint64_t change() {
        ++state_.revision;
        wake();
        return state_.revision;
    }

    void loop(ALooper* looper) {
        auto* choreographer = AChoreographer_getInstance();
        if (!looper || !choreographer) {
            throw std::runtime_error("Android frame scheduler unavailable");
        }
        auto renderer = horizon::createVulkanRenderer({VK_KHR_ANDROID_SURFACE_EXTENSION_NAME, surface, extent}, log);
        horizon::Engine engine(*renderer, log);
        uint64_t lastResize = 0;
        for (;;) {
            State pending;
            {
                const std::lock_guard lock(mutex_);
                pending = state_;
            }
            if (pending.stop) {
                break;
            }

            engine.setActive(pending.active);
            engine.setWindow(pending.window);
            if (pending.resize != lastResize) {
                engine.resize();
                lastResize = pending.resize;
            }
            {
                const std::lock_guard lock(mutex_);
                if (applied_ != pending.revision) {
                    applied_ = pending.revision;
                    acknowledged_.notify_all();
                }
            }

            if (frameDue_) {
                frameDue_ = false;
                if (engine.tick() == horizon::FrameResult::stopped) {
                    throw std::runtime_error("Vulkan rendering stopped. Check logcat for the cause.");
                }
            }
            if (engine.ready() && !callbackPending_) {
                callbackPending_ = true;
                AChoreographer_postFrameCallback64(choreographer, frame, this);
            }
            if (ALooper_pollOnce(-1, nullptr, nullptr, nullptr) == ALOOPER_POLL_ERROR) {
                throw std::runtime_error("Android render looper failed");
            }
        }
    }

    void run() noexcept {
        try {
            auto* looper = ALooper_prepare(0);
            {
                const std::lock_guard lock(mutex_);
                looper_ = looper;
            }
            loop(looper);
        } catch (const std::exception& error) {
            log(LogLevel::error, error.what());
            ANativeActivity_finish(activity_);
        } catch (...) {
            log(LogLevel::error, "Unexpected Android renderer failure");
            ANativeActivity_finish(activity_);
        }
        const std::lock_guard lock(mutex_);
        looper_ = nullptr;
        workerExited_ = true;
        acknowledged_.notify_all();
    }

    ANativeActivity* activity_;
    std::mutex mutex_;
    std::condition_variable acknowledged_;
    State state_;
    ALooper* looper_ = nullptr;
    uint64_t applied_ = 0;
    bool workerExited_ = false;
    bool callbackPending_ = false;
    bool frameDue_ = false;
    std::thread worker_;
};

AndroidApp& app(ANativeActivity* activity) {
    return *static_cast<AndroidApp*>(activity->instance);
}

} // namespace

extern "C" __attribute__((visibility("default")))
void ANativeActivity_onCreate(ANativeActivity* activity, void*, size_t) {
    try {
        activity->instance = new AndroidApp(activity);
    } catch (const std::exception& error) {
        log(LogLevel::error, error.what());
        ANativeActivity_finish(activity);
        return;
    }
    activity->callbacks->onResume = [](ANativeActivity* a) { app(a).active(true); };
    activity->callbacks->onPause = [](ANativeActivity* a) { app(a).active(false); };
    activity->callbacks->onStop = [](ANativeActivity* a) { app(a).active(false); };
    activity->callbacks->onNativeWindowCreated = [](ANativeActivity* a, ANativeWindow* w) { app(a).windowCreated(w); };
    activity->callbacks->onNativeWindowResized = [](ANativeActivity* a, ANativeWindow* w) { app(a).windowResized(w); };
    activity->callbacks->onNativeWindowDestroyed = [](ANativeActivity* a, ANativeWindow* w) { app(a).windowDestroyed(w); };
    activity->callbacks->onInputQueueCreated = [](ANativeActivity*, AInputQueue* queue) {
        AInputQueue_attachLooper(queue, ALooper_forThread(), 0, handleInput, queue);
    };
    activity->callbacks->onInputQueueDestroyed = [](ANativeActivity*, AInputQueue* queue) {
        AInputQueue_detachLooper(queue);
    };
    activity->callbacks->onDestroy = [](ANativeActivity* a) {
        delete &app(a);
        a->instance = nullptr;
    };
}
