#pragma once

#include <chrono>
#include <string_view>

namespace horizon {

enum class LogLevel { info, warning, error };
using Log = void (*)(LogLevel, std::string_view) noexcept;

enum class FrameResult { skipped, submitted, stopped };

class RenderBackend {
public:
    virtual ~RenderBackend() = default;
    virtual void setWindow(void* window) noexcept = 0;
    virtual void resize() noexcept = 0;
    virtual FrameResult draw() = 0;
};

class Engine {
public:
    Engine(RenderBackend& renderer, Log log) noexcept;
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void setWindow(void* window) noexcept;
    void resize() noexcept;
    void setActive(bool active) noexcept;
    [[nodiscard]] bool ready() const noexcept;
    [[nodiscard]] FrameResult tick() noexcept;

private:
    using Clock = std::chrono::steady_clock;

    RenderBackend& renderer_;
    Log log_;
    void* window_ = nullptr;
    bool active_ = false;
    bool failed_ = false;
    bool firstFrame_ = true;
    unsigned measuredFrames_ = 0;
    Clock::time_point lastSubmission_{};
    Clock::duration submissionInterval_{};
};

} // namespace horizon
