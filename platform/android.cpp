#define VK_USE_PLATFORM_ANDROID_KHR
#include "vulkan_renderer.hpp"
#include "ui_screen.hpp"

#include <android/choreographer.h>
#include <android/input.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>

#include <algorithm>
#include <array>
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

    void attachInput(AInputQueue* queue) {
        inputQueue_ = queue;
        AInputQueue_attachLooper(queue, ALooper_forThread(), 0, handleInput, this);
    }

    void detachInput(AInputQueue* queue) {
        AInputQueue_detachLooper(queue);
        inputQueue_ = nullptr;
        enqueue({horizon::ui::EventKind::cancel});
    }

    void metrics(float scale, float textScale, horizon::ui::Insets insets) {
        const std::lock_guard lock(mutex_);
        state_.dpiScale = scale;
        state_.textScale = textScale;
        state_.insets = insets;
        wake();
    }

    void enqueue(horizon::ui::Event event) {
        const std::lock_guard lock(mutex_);
        if (!state_.active && event.kind != horizon::ui::EventKind::cancel) {
            return;
        }
        if (pendingCount_ == pendingEvents_.size()) {
            pendingCount_ = 0;
            pendingEvents_[pendingCount_++] = {horizon::ui::EventKind::cancel};
        }
        pendingEvents_[pendingCount_++] = event;
        wake();
    }

    void active(bool active) {
        std::unique_lock lock(mutex_);
        state_.active = active;
        if (!active) {
            pendingCount_ = 0;
            pendingEvents_[pendingCount_++] = {horizon::ui::EventKind::cancel};
        }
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
        float dpiScale = 1;
        float textScale = 1;
        horizon::ui::Insets insets{};
    };

    bool motion(const AInputEvent* event) {
        const int action = AMotionEvent_getAction(event);
        const int flag = action & AMOTION_EVENT_ACTION_MASK;
        using horizon::ui::EventKind;
        const auto queuePointer = [&](EventKind kind, std::size_t index) {
            enqueue({kind, AMotionEvent_getPointerId(event, index), AMotionEvent_getX(event, index),
                     AMotionEvent_getY(event, index), true});
        };
        switch (flag) {
        case AMOTION_EVENT_ACTION_DOWN:
        case AMOTION_EVENT_ACTION_POINTER_DOWN:
            queuePointer(EventKind::down, static_cast<std::size_t>(action >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT));
            return true;
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_POINTER_UP:
            queuePointer(EventKind::up, static_cast<std::size_t>(action >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT));
            return true;
        case AMOTION_EVENT_ACTION_MOVE:
            for (std::size_t i = 0; i < AMotionEvent_getPointerCount(event); ++i) {
                queuePointer(EventKind::move, i);
            }
            return true;
        case AMOTION_EVENT_ACTION_CANCEL:
            enqueue({EventKind::cancel});
            return true;
        default:
            return false;
        }
    }

    static int handleInput(int, int, void* context) {
        auto& self = *static_cast<AndroidApp*>(context);
        AInputEvent* event = nullptr;
        while (AInputQueue_getEvent(self.inputQueue_, &event) >= 0) {
            if (!AInputQueue_preDispatchEvent(self.inputQueue_, event)) {
                const bool handled = AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION && self.motion(event);
                AInputQueue_finishEvent(self.inputQueue_, event, handled ? 1 : 0);
            }
        }
        return 1;
    }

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
        std::filesystem::path profile;
        if (activity_->internalDataPath && activity_->internalDataPath[0] != '\0') {
            profile = std::filesystem::path(activity_->internalDataPath) / "profile.hzn";
        }
        horizon::app::UiScreen ui(profile);
        auto renderer = horizon::createVulkanRenderer(
            {VK_KHR_ANDROID_SURFACE_EXTENSION_NAME, surface, extent, &ui, horizon::app::UiScreen::render}, log);
        horizon::Engine engine(*renderer, log);
        uint64_t lastResize = 0;
        ANativeWindow* lastWindow = nullptr;
        for (;;) {
            State pending;
            std::array<horizon::ui::Event, 128> events{};
            std::size_t number = 0;
            {
                const std::lock_guard lock(mutex_);
                pending = state_;
                number = pendingCount_;
                std::copy_n(pendingEvents_.begin(), number, events.begin());
                pendingCount_ = 0;
            }
            if (pending.stop) {
                break;
            }

            ui.metrics(pending.dpiScale, pending.insets, pending.textScale);
            if (!pending.window || !pending.active || pending.resize != lastResize || pending.window != lastWindow) {
                ui.event({horizon::ui::EventKind::cancel});
                number = 0;
            }
            lastWindow = pending.window;
            for (std::size_t i = 0; i < number; ++i) {
                if (ui.event(events[i])) {
                    ANativeActivity_finish(activity_);
                    return;
                }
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
    std::array<horizon::ui::Event, 128> pendingEvents_{};
    std::size_t pendingCount_ = 0;
    AInputQueue* inputQueue_ = nullptr;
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
    const auto env = activity->env;
    const auto cls = env->GetObjectClass(activity->clazz);
    const auto attach = env->GetMethodID(cls, "setNativeHandle", "(J)V");
    env->CallVoidMethod(activity->clazz, attach, reinterpret_cast<jlong>(activity->instance));
    env->DeleteLocalRef(cls);
    activity->callbacks->onResume = [](ANativeActivity* a) { app(a).active(true); };
    activity->callbacks->onPause = [](ANativeActivity* a) { app(a).active(false); };
    activity->callbacks->onStop = [](ANativeActivity* a) { app(a).active(false); };
    activity->callbacks->onNativeWindowCreated = [](ANativeActivity* a, ANativeWindow* w) { app(a).windowCreated(w); };
    activity->callbacks->onNativeWindowResized = [](ANativeActivity* a, ANativeWindow* w) { app(a).windowResized(w); };
    activity->callbacks->onNativeWindowDestroyed = [](ANativeActivity* a, ANativeWindow* w) { app(a).windowDestroyed(w); };
    activity->callbacks->onInputQueueCreated = [](ANativeActivity* a, AInputQueue* queue) {
        app(a).attachInput(queue);
    };
    activity->callbacks->onInputQueueDestroyed = [](ANativeActivity* a, AInputQueue* queue) {
        app(a).detachInput(queue);
    };
    activity->callbacks->onDestroy = [](ANativeActivity* a) {
        delete &app(a);
        a->instance = nullptr;
    };
}

extern "C" JNIEXPORT void JNICALL
Java_com_ilnur14evro_horizon_HorizonActivity_submitMetrics(JNIEnv*, jclass, jlong handle, jfloat scale, jfloat textScale,
                                                          jint left, jint top, jint right, jint bottom) {
    if (handle) {
        reinterpret_cast<AndroidApp*>(handle)->metrics(scale, textScale,
            {static_cast<float>(left), static_cast<float>(top), static_cast<float>(right), static_cast<float>(bottom)});
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_ilnur14evro_horizon_HorizonActivity_submitBack(JNIEnv*, jclass, jlong handle) {
    if (handle) {
        reinterpret_cast<AndroidApp*>(handle)->enqueue({horizon::ui::EventKind::back});
    }
}
