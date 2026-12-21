#pragma once

#include "ui_input.hpp"

namespace horizon::app {

class UiScreen {
public:
    void metrics(float dpiScale, ui::Insets insets, float textScale = 1);
    bool event(ui::Event event);
    void paint(ui::Canvas& canvas, ui::Rect viewport);
    static void render(void* context, ui::Canvas& canvas, ui::Rect viewport);

private:
    ui::Input input_;
    ui::Insets insets_{};
    float scale_ = 1;
    float textScale_ = 1;
    unsigned confirmations_ = 0;
    bool modal_ = false;
};

} // namespace horizon::app
