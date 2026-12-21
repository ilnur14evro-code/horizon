#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace horizon::ui {

struct Rect {
    float x, y, width, height;
};

struct Color {
    float red, green, blue, alpha;
};

enum class Texture { solid, testPattern };

struct Vertex {
    float x, y, u, v;
    Color tint;
};

class Canvas {
public:
    static constexpr std::size_t maxQuads = 2048;
    static constexpr std::size_t maxVertices = maxQuads * 6;

    Canvas();
    void begin(Rect surface);
    [[nodiscard]] bool quad(Rect bounds, Color linearTint, Rect clip, Texture texture = Texture::solid);
    [[nodiscard]] bool image(Rect bounds, Color linearTint, Rect clip, Rect uv);
    [[nodiscard]] std::span<const Vertex> vertices() const noexcept { return vertices_; }

private:
    Rect surface_{};
    std::vector<Vertex> vertices_;
};

} // namespace horizon::ui
