#include "engine.hpp"

#include <cstdlib>
#include <stdexcept>

namespace {

class Backend final : public horizon::RenderBackend {
public:
    void setWindow(void* window) noexcept override { attached = window; }
    void resize() noexcept override { ++resizes; }
    horizon::FrameResult draw() override {
        ++draws;
        if (fail) {
            throw std::runtime_error("Draw failed");
        }
        return horizon::FrameResult::submitted;
    }
    void* attached = nullptr;
    unsigned draws = 0;
    unsigned resizes = 0;
    bool fail = false;
};

void check(bool condition) {
    if (!condition) {
        std::abort();
    }
}

void ignore(horizon::LogLevel, std::string_view) noexcept {}

} // namespace

int main() {
    using horizon::FrameResult;

    Backend renderer;
    int firstWindow = 0;
    int restoredWindow = 0;
    {
        horizon::Engine engine(renderer, ignore);
        engine.setActive(true);
        check(engine.tick() == FrameResult::skipped && renderer.draws == 0);
        engine.setWindow(&firstWindow);
        check(renderer.attached == &firstWindow && engine.tick() == FrameResult::submitted);
        engine.setActive(false);
        check(engine.tick() == FrameResult::skipped && renderer.draws == 1);
        engine.setWindow(nullptr);
        engine.setActive(true);
        check(renderer.attached == nullptr && engine.tick() == FrameResult::skipped);
        engine.setWindow(&restoredWindow);
        engine.resize();
        check(renderer.attached == &restoredWindow && renderer.resizes == 1);
        check(engine.tick() == FrameResult::submitted);
        renderer.fail = true;
        check(engine.tick() == FrameResult::stopped && !engine.ready());
        check(engine.tick() == FrameResult::skipped && renderer.draws == 3);
        renderer.fail = false;
        engine.setWindow(&restoredWindow);
        check(engine.tick() == FrameResult::skipped && renderer.draws == 3);
        engine.setWindow(&firstWindow);
        check(engine.ready() && engine.tick() == FrameResult::submitted && renderer.draws == 4);
    }
    check(renderer.attached == nullptr);
}
