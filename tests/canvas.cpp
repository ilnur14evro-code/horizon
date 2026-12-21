#include "canvas.hpp"

#include <cmath>
#include <cstdlib>

namespace {

void check(bool value) {
    if (!value) {
        std::abort();
    }
}

} // namespace

int main() {
    using namespace horizon::ui;
    const Rect surface{0, 0, 100, 100};
    const Color white{1, 1, 1, 0.5f};
    Canvas canvas;
    canvas.begin(surface);
    check(!canvas.quad({-20, -20, 10, 10}, white, surface));
    check(canvas.vertices().empty());
    check(canvas.quad({0, 0, 100, 100}, white, {25, 30, 50, 40}, Texture::testPattern));
    const auto first = canvas.vertices().front();
    check(std::abs(first.x + 0.5f) < 0.0001f && std::abs(first.y + 0.4f) < 0.0001f);
    check(std::abs(first.u - (2.5f / 128)) < 0.0001f && std::abs(first.v - (0.6f / 64)) < 0.0001f);
    check(canvas.quad(surface, white, surface));
    check(canvas.vertices().size() == 12 && canvas.vertices()[6].u == 0.5f / 128);
    canvas.begin(surface);
    for (std::size_t i = 0; i < Canvas::maxQuads; ++i) {
        check(canvas.quad(surface, white, surface));
    }
    check(!canvas.quad(surface, white, surface));
    check(canvas.vertices().size() == Canvas::maxVertices);
    canvas.begin({0, 0, 0, 0});
    check(canvas.vertices().empty() && !canvas.quad(surface, white, surface));
}
