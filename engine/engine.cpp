#include "engine.hpp"
#include "horizon_version.h"

#include <algorithm>
#include <cstdio>
#include <exception>

namespace horizon {

Engine::Engine(RenderBackend& renderer, Log log) noexcept : renderer_(renderer), log_(log) {
    log_(LogLevel::info, "HORIZON Engine " HORIZON_VERSION_STRING " initialized");
}

Engine::~Engine() {
    setWindow(nullptr);
    log_(LogLevel::info, "HORIZON Engine stopped");
}

void Engine::setWindow(void* window) noexcept {
    if (window_ == window) {
        return;
    }
    renderer_.setWindow(window);
    window_ = window;
    failed_ = false;
    firstFrame_ = true;
    lastSubmission_ = {};
    measuredFrames_ = 0;
    submissionInterval_ = {};
}

void Engine::resize() noexcept {
    if (window_) {
        renderer_.resize();
    }
}

void Engine::setActive(bool active) noexcept {
    if (active_ == active) {
        return;
    }
    active_ = active;
    lastSubmission_ = {};
    measuredFrames_ = 0;
    submissionInterval_ = {};
    log_(LogLevel::info, active ? "Rendering resumed" : "Rendering paused");
}

bool Engine::ready() const noexcept {
    return active_ && window_ && !failed_;
}

FrameResult Engine::tick() noexcept {
    if (!ready()) {
        return FrameResult::skipped;
    }

    try {
        const FrameResult result = renderer_.draw();
        if (result == FrameResult::stopped) {
            failed_ = true;
            return result;
        }
        if (result == FrameResult::submitted) {
            const auto now = Clock::now();
            if (firstFrame_) {
                log_(LogLevel::info, "First Vulkan frame queued for presentation");
                firstFrame_ = false;
            }
            if (lastSubmission_ != Clock::time_point{}) {
                submissionInterval_ += now - lastSubmission_;
                if (++measuredFrames_ == 300) {
                    const double mean = std::chrono::duration<double, std::milli>(submissionInterval_).count()
                                        / measuredFrames_;
                    char message[96];
                    const int length = std::snprintf(message, sizeof(message), "Mean CPU presentation interval: %.2f ms", mean);
                    if (length > 0) {
                        log_(LogLevel::info, {message, std::min(static_cast<std::size_t>(length), sizeof(message) - 1)});
                    }
                    measuredFrames_ = 0;
                    submissionInterval_ = {};
                }
            }
            lastSubmission_ = now;
        }
        return result;
    } catch (const std::exception& error) {
        log_(LogLevel::error, error.what());
    } catch (...) {
        log_(LogLevel::error, "Unexpected renderer failure");
    }

    failed_ = true;
    return FrameResult::stopped;
}

} // namespace horizon
