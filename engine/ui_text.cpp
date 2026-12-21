#include "ui_text.hpp"

#include <algorithm>
#include <cmath>

namespace horizon::ui {
namespace {

struct Glyph {
    char32_t character;
    std::array<std::uint8_t, 7> rows;
};

// Original 5×7 technical lettering for the prototype. Small Cyrillic and Latin
// letters use the capital drawings until the production typeface is approved.
constexpr Glyph glyphs[]{
    {U'A',{14,17,17,31,17,17,17}}, {U'B',{30,17,17,30,17,17,30}},
    {U'C',{15,16,16,16,16,16,15}}, {U'D',{30,17,17,17,17,17,30}},
    {U'E',{31,16,16,30,16,16,31}}, {U'F',{31,16,16,30,16,16,16}},
    {U'G',{15,16,16,23,17,17,15}}, {U'H',{17,17,17,31,17,17,17}},
    {U'I',{31,4,4,4,4,4,31}}, {U'J',{7,2,2,2,18,18,12}},
    {U'K',{17,18,20,24,20,18,17}}, {U'L',{16,16,16,16,16,16,31}},
    {U'M',{17,27,21,21,17,17,17}}, {U'N',{17,25,21,19,17,17,17}},
    {U'O',{14,17,17,17,17,17,14}}, {U'P',{30,17,17,30,16,16,16}},
    {U'Q',{14,17,17,17,21,18,13}}, {U'R',{30,17,17,30,20,18,17}},
    {U'S',{15,16,16,14,1,1,30}}, {U'T',{31,4,4,4,4,4,4}},
    {U'U',{17,17,17,17,17,17,14}}, {U'V',{17,17,17,17,10,10,4}},
    {U'W',{17,17,17,21,21,27,17}}, {U'X',{17,17,10,4,10,17,17}},
    {U'Y',{17,17,10,4,4,4,4}}, {U'Z',{31,1,2,4,8,16,31}},
    {U'0',{14,17,19,21,25,17,14}}, {U'1',{4,12,4,4,4,4,14}},
    {U'2',{14,17,1,2,4,8,31}}, {U'3',{30,1,1,14,1,1,30}},
    {U'4',{2,6,10,18,31,2,2}}, {U'5',{31,16,16,30,1,1,30}},
    {U'6',{14,16,16,30,17,17,14}}, {U'7',{31,1,2,4,8,8,8}},
    {U'8',{14,17,17,14,17,17,14}}, {U'9',{14,17,17,15,1,1,14}},
    {U'Б',{31,16,16,30,17,17,30}}, {U'Г',{31,16,16,16,16,16,16}},
    {U'Д',{6,10,10,10,10,31,17}}, {U'Ё',{10,0,31,16,30,16,31}},
    {U'Ж',{21,21,14,4,14,21,21}}, {U'З',{30,1,1,14,1,1,30}},
    {U'И',{17,17,19,21,25,17,17}}, {U'Й',{10,4,17,19,21,25,17}},
    {U'Л',{7,9,9,9,9,9,17}}, {U'П',{31,17,17,17,17,17,17}},
    {U'У',{17,17,17,15,1,1,30}}, {U'Ф',{4,14,21,21,21,14,4}},
    {U'Ц',{18,18,18,18,18,31,1}}, {U'Ч',{17,17,17,15,1,1,1}},
    {U'Ш',{21,21,21,21,21,21,31}}, {U'Щ',{21,21,21,21,21,31,1}},
    {U'Ъ',{24,8,8,14,9,9,14}}, {U'Ы',{17,17,17,29,21,21,29}},
    {U'Ь',{16,16,16,30,17,17,30}}, {U'Э',{30,1,1,15,1,1,30}},
    {U'Ю',{18,21,21,29,21,21,18}}, {U'Я',{15,17,17,15,5,9,17}},
    {U'-',{0,0,0,31,0,0,0}}, {U'.',{0,0,0,0,0,12,12}},
    {U',',{0,0,0,0,0,4,8}}, {U':',{0,12,12,0,12,12,0}},
    {U'/',{1,1,2,4,8,16,16}}, {U'%',{17,2,4,4,8,16,17}},
    {U'+',{0,4,4,31,4,4,0}}, {U'!',{4,4,4,4,4,0,4}},
    {U'?',{14,17,1,2,4,0,4}}, {U'(',{2,4,8,8,8,4,2}},
    {U')',{8,4,2,2,2,4,8}}, {U'×',{0,17,10,4,10,17,0}},
    {U'«',{0,0,10,20,10,0,0}}, {U'»',{0,0,10,5,10,0,0}},
    {U'№',{17,25,21,19,17,0,7}}, {U'₽',{30,17,17,30,16,30,16}},
};

constexpr unsigned columns = atlasWidth / 8;
constexpr unsigned firstGlyph = 1;
static_assert(std::size(glyphs) + firstGlyph <= columns * (atlasHeight / 8));

char32_t capital(char32_t c) {
    if ((c >= U'a' && c <= U'z') || (c >= U'а' && c <= U'я')) {
        c -= 32;
    }
    constexpr std::u32string_view russian = U"АВЕКМНОРСТХ";
    constexpr std::u32string_view latin = U"ABEKMHOPCTX";
    const auto match = russian.find(c);
    if (match != std::u32string_view::npos) {
        return latin[match];
    }
    if (c == U'ё') return U'Ё';
    if (c == U'–' || c == U'—' || c == U'−') return U'-';
    return c;
}

unsigned indexOf(char32_t c) {
    c = capital(c);
    for (unsigned i = 0; i < std::size(glyphs); ++i) {
        if (glyphs[i].character == c) {
            return i + firstGlyph;
        }
    }
    if (c != U'?') {
        return indexOf(U'?');
    }
    return 0;
}

} // namespace

AtlasPixels createTechnicalAtlas() {
    AtlasPixels pixels{};
    const auto write = [&](unsigned x, unsigned y, std::array<std::uint8_t, 4> color) {
        std::copy(color.begin(), color.end(), pixels.begin() + (y * atlasWidth + x) * 4);
    };
    constexpr std::array<std::uint8_t, 4> white{255, 255, 255, 255};
    for (unsigned y = 0; y < 2; ++y) {
        for (unsigned x = 0; x < 4; ++x) {
            write(x, y, x < 2 ? white : (x+y)%2 ? std::array<std::uint8_t,4>{226,224,218,180}
                                               : std::array<std::uint8_t,4>{185,154,112,255});
        }
    }
    for (unsigned i = 0; i < std::size(glyphs); ++i) {
        const unsigned x = ((i + firstGlyph) % columns) * 8;
        const unsigned y = ((i + firstGlyph) / columns) * 8;
        for (unsigned r = 0; r < 7; ++r) {
            for (unsigned c = 0; c < 5; ++c) {
                if (glyphs[i].rows[r] & (16u >> c)) {
                    write(x + c, y + r, white);
                }
            }
        }
    }
    return pixels;
}

char32_t takeUtf8(std::string_view& text) {
    if (text.empty()) return U'\0';
    const auto first = static_cast<unsigned char>(text.front());
    text.remove_prefix(1);
    if (first < 0x80) return first;

    const unsigned count = first >= 0xf0 ? 3 : first >= 0xe0 ? 2 : 1;
    if (first < 0xc2 || first > 0xf4 || text.size() < count) return U'\ufffd';
    char32_t value = first & (0x7fu >> (count + 1));
    for (unsigned i = 0; i < count; ++i) {
        const auto next = static_cast<unsigned char>(text[i]);
        if ((next & 0xc0) != 0x80) return U'\ufffd';
        value = (value << 6) | (next & 0x3f);
    }
    text.remove_prefix(count);
    const char32_t minimum[]{0, 0x80, 0x800, 0x10000};
    if (value < minimum[count] || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
        return U'\ufffd';
    }
    return value;
}

void drawText(Canvas& canvas, std::string_view text, Rect box, float pixel, Color color, bool centered) {
    if (pixel < 1 || !std::isfinite(pixel) || !std::isfinite(box.width) || box.width < 5 * pixel) return;
    const auto maxColumns = std::clamp(std::floor((box.width+pixel) / (6 * pixel)), 1.0f, 4096.0f);
    const float lineWidth = 6 * pixel;
    float y = box.y;
    while (!text.empty() && y + 7 * pixel <= box.y + box.height) {
        auto rest = text;
        std::size_t columnsOnLine = 0;
        auto afterSpace = rest;
        std::size_t columnsAtSpace = 0;
        while (!rest.empty() && columnsOnLine < static_cast<std::size_t>(maxColumns)) {
            const auto c = takeUtf8(rest);
            if (c == U'\n') break;
            ++columnsOnLine;
            if (c == U' ') {
                afterSpace = rest;
                columnsAtSpace = columnsOnLine;
            }
        }
        if (!rest.empty() && columnsOnLine == static_cast<std::size_t>(maxColumns) &&
            rest.front() != '\n' && rest.front() != ' ' && columnsAtSpace > 0) {
            rest = afterSpace;
            columnsOnLine = columnsAtSpace - 1;
        }
        float x = centered ? box.x + (box.width - static_cast<float>(columnsOnLine) * lineWidth + pixel) / 2 : box.x;
        for (std::size_t i = 0; i < columnsOnLine; ++i) {
            const auto c = takeUtf8(text);
            if (c != U' ') {
                const unsigned glyph = indexOf(c);
                const Rect uv{static_cast<float>((glyph % columns) * 8) / atlasWidth,
                              static_cast<float>((glyph / columns) * 8) / atlasHeight,
                              5.0f / atlasWidth, 7.0f / atlasHeight};
                (void)canvas.image({x, y, 5*pixel, 7*pixel}, color, box, uv);
            }
            x += lineWidth;
        }
        text = rest;
        while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
        y += 9 * pixel;
    }
}

} // namespace horizon::ui
