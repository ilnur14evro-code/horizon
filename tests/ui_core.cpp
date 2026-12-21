#include "ui_input.hpp"
#include "ui_text.hpp"

#include <array>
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
    const Rect clip{0, 0, 100, 100};
    const Rect safe = safeArea(clip, {10, 4, 20, 6});
    check(safe.x == 10 && safe.y == 4 && safe.width == 70 && safe.height == 90);
    std::array<Button, 3> buttons{{{1,{5,5,50,20},safe},{2,{5,30,50,20},safe,false},{3,{5,55,50,20},safe}}};
    Input input;
    input.setButtons(buttons, 1);
    check(input.focused() == 1);
    input.apply({EventKind::next});
    check(input.focused() == 3);
    check(input.apply({EventKind::activate}).id == 3);
    input.apply({EventKind::down,7,30,15,true});
    check(input.pressed() == 1);
    check(input.apply({EventKind::up,8,30,15,true}).kind == ActionKind::none);
    check(input.apply({EventKind::up,7,30,15,true}).id == 1);
    input.apply({EventKind::down,1,30,15});
    input.apply({EventKind::cancel});
    check(input.apply({EventKind::up,1,30,15}).kind == ActionKind::none);
    input.apply({EventKind::down,1,30,15});
    buttons[0].rect.x += 1;
    input.setButtons(buttons);
    check(input.apply({EventKind::up,1,30,15}).kind == ActionKind::none);
    check(input.apply({EventKind::back}).kind == ActionKind::back);
    std::string_view encoded = "ЁюH";
    check(takeUtf8(encoded) == U'Ё' && takeUtf8(encoded) == U'ю' && takeUtf8(encoded) == U'H' && encoded.empty());
    std::string_view invalid = "\xED\xA0\x80Z";
    check(takeUtf8(invalid) == U'\uFFFD' && takeUtf8(invalid) == U'Z');
    Canvas canvas;
    canvas.begin(clip);
    drawText(canvas, "Ёж A9", clip, 2, {1,1,1,1}, true);
    check(canvas.vertices().size() == 24);
    const auto atlas = createTechnicalAtlas();
    check(atlas[3] == 255);
}
