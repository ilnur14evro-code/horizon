#include "canvas.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace horizon::ui {
namespace {

bool usable(Rect rect) {
    return rect.width > 0 && rect.height > 0 && std::isfinite(rect.x) && std::isfinite(rect.y)
           && std::isfinite(rect.x + rect.width) && std::isfinite(rect.y + rect.height);
}

} // namespace

Canvas::Canvas() {
    vertices_.reserve(maxVertices);
}

void Canvas::begin(Rect surface) {
    surface_ = surface;
    vertices_.clear();
}

bool Canvas::quad(Rect bounds, Color tint, Rect clip, Texture texture) {
    if (!usable(surface_) || !usable(bounds) || !usable(clip) || vertices_.size() == maxVertices) {
        return false;
    }
    const float left = std::max({surface_.x, bounds.x, clip.x});
    const float top = std::max({surface_.y, bounds.y, clip.y});
    const float right = std::min({surface_.x + surface_.width, bounds.x + bounds.width, clip.x + clip.width});
    const float bottom = std::min({surface_.y + surface_.height, bounds.y + bounds.height, clip.y + clip.height});
    if (left >= right || top >= bottom) {
        return false;
    }

    // The white texel uses its center. The test image occupies the right half of the 4×2 atlas.
    const Rect uv = texture == Texture::testPattern ? Rect{0.5f, 0, 0.5f, 1} : Rect{0.125f, 0.25f, 0, 0};
    const auto vertex = [&](float x, float y) {
        return Vertex{(x - surface_.x) * 2 / surface_.width - 1,
                      (y - surface_.y) * 2 / surface_.height - 1,
                      uv.x + uv.width * (x - bounds.x) / bounds.width,
                      uv.y + uv.height * (y - bounds.y) / bounds.height, tint};
    };
    const auto tl = vertex(left, top);
    const auto tr = vertex(right, top);
    const auto bl = vertex(left, bottom);
    const auto br = vertex(right, bottom);
    const std::array quad{tl, tr, bl, tr, br, bl};
    vertices_.insert(vertices_.end(), quad.begin(), quad.end());
    return true;
}

} // namespace horizon::ui
