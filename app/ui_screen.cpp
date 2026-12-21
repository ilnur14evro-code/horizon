#include "ui_screen.hpp"
#include "ui_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace horizon::app {
namespace {

using ui::Color;
using ui::ControlId;
using ui::Rect;
constexpr ControlId openModal = 1, increment = 2, dismiss = 3;
constexpr Color background{0.010f, 0.013f, 0.016f, 1.0f};
constexpr Color panel{0.018f, 0.022f, 0.026f, 1.0f};
constexpr Color text{0.760f, 0.745f, 0.701f, 1.0f};
constexpr Color brass{0.485f, 0.323f, 0.162f, 1.0f};

void drawButton(ui::Canvas& canvas, const ui::Input& input, const ui::Button& button,
                std::string_view title, float scale, float pixel) {
    const bool highlighted = button.id == input.focused() || button.id == input.hovered();
    (void)canvas.quad(button.rect, button.id == input.pressed() ? background : panel, button.clip);
    if (highlighted) {
        (void)canvas.quad({button.rect.x, button.rect.y, 2*scale, button.rect.height}, brass, button.clip);
    }
    const auto label = ui::intersection(button.rect, button.clip);
    ui::drawText(canvas, title, {label.x + 6*scale, label.y+(label.height-16*pixel)/2, label.width-12*scale, std::min(label.height, 16*pixel)},
                 pixel, text, true);
}

} // namespace

void UiScreen::metrics(float dpiScale, ui::Insets insets, float textScale) {
    const float newScale = std::isfinite(dpiScale) ? std::clamp(dpiScale, 0.5f, 5.0f) : scale_;
    const float newTextScale = std::isfinite(textScale) ? std::clamp(textScale, 0.8f, 2.0f) : textScale_;
    if (newScale != scale_ || newTextScale != textScale_ || insets.left != insets_.left || insets.top != insets_.top
        || insets.right != insets_.right || insets.bottom != insets_.bottom) {
        input_.apply({ui::EventKind::cancel});
        input_.setButtons({});
    }
    scale_ = newScale;
    textScale_ = newTextScale;
    insets_ = insets;
}

bool UiScreen::event(ui::Event event) {
    const auto action = input_.apply(event);
    if (action.kind == ui::ActionKind::back && !modal_) return true;
    if (action.kind == ui::ActionKind::back || (action.kind == ui::ActionKind::activate && action.id == dismiss)) {
        modal_ = false;
        input_.setButtons({});
    } else if (action.kind == ui::ActionKind::activate && action.id == openModal) {
        modal_ = true;
        input_.setButtons({});
    } else if (action.kind == ui::ActionKind::activate && action.id == increment) {
        if (confirmations_ < 999) ++confirmations_;
    }
    return false;
}

void UiScreen::paint(ui::Canvas& canvas, Rect viewport) {
    const Rect safe = ui::safeArea(viewport, insets_);
    (void)canvas.quad(viewport, background, viewport);
    const float pixel = std::max(1.0f, std::round(scale_ * textScale_ * 2));
    const float row = std::max(48*scale_, 18*pixel);
    const float gap = 8*scale_;
    const float width = std::min(safe.width - 16*scale_, 360*scale_);
    const float x = safe.x + (safe.width-width)/2;
    const float y = safe.y + std::max(8*scale_, (safe.height - row*3 - gap*3)/2);
    const Rect heading{x, y, width, row};
    ui::drawText(canvas, "HORIZON / UI", heading, pixel, text, true);
    std::array<ui::Button, 2> buttons{{
        {openModal,{x,y+row+gap,width,row},safe},
        {increment,{x,y+2*(row+gap),width,row},safe},
    }};
    if (!modal_) {
        input_.setButtons(buttons, openModal);
    }
    drawButton(canvas, input_, buttons[0], "ОТКРЫТЬ ОКНО", scale_, pixel);
    const std::string count = "ПОДТВЕРЖДЕНИЯ: " + std::to_string(confirmations_);
    drawButton(canvas, input_, buttons[1], count, scale_, pixel);

    if (modal_) {
        (void)canvas.quad(viewport, {0,0,0,0.55f}, viewport);
        const Rect card{x, y, width, 3*row+gap*2};
        (void)canvas.quad(card, panel, safe);
        const auto copy = ui::intersection({x+8*scale_,y+12*scale_,width-16*scale_,row}, safe);
        ui::drawText(canvas, "МОДАЛЬНОЕ ОКНО", copy, pixel, text, true);
        const ui::Button button{dismiss, {x+8*scale_,y+row+gap,width-16*scale_,row}, safe};
        input_.setButtons(std::span<const ui::Button>(&button, 1), dismiss);
        drawButton(canvas, input_, button, "НАЗАД", scale_, pixel);
    }
}

void UiScreen::render(void* context, ui::Canvas& canvas, Rect viewport) {
    static_cast<UiScreen*>(context)->paint(canvas, viewport);
}

} // namespace horizon::app
