#pragma once

#include "canvas.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace horizon::ui {

inline constexpr unsigned atlasWidth = 128;
inline constexpr unsigned atlasHeight = 64;
using AtlasPixels = std::array<std::uint8_t, atlasWidth * atlasHeight * 4>;

AtlasPixels createTechnicalAtlas();
char32_t takeUtf8(std::string_view& text);
void drawText(Canvas& canvas, std::string_view text, Rect box, float pixel, Color color,
              bool centered = false);

} // namespace horizon::ui
