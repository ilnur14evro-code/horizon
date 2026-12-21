#pragma once

#include "ui_input.hpp"
#include "menu_flow.hpp"

namespace horizon::app {

class UiScreen {
public:
    void metrics(float dpiScale, ui::Insets insets, float textScale = 1);
    bool event(ui::Event event);
    void requestClose();
    void paint(ui::Canvas& canvas, ui::Rect viewport);
    static void render(void* context, ui::Canvas& canvas, ui::Rect viewport);

private:
    ui::Input input_;
    ui::Insets insets_{};
    float scale_ = 1;
    float textScale_ = 1;
    MenuFlow menu_;
};

} // namespace horizon::app
