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
constexpr ControlId id(Command command) { return static_cast<ControlId>(command); }
constexpr Color background{0.010f, 0.013f, 0.016f, 1.0f};
constexpr Color panel{0.018f, 0.022f, 0.026f, 1.0f};
constexpr Color text{0.760f, 0.745f, 0.701f, 1.0f};
constexpr Color brass{0.485f, 0.323f, 0.162f, 1.0f};

void drawButton(ui::Canvas& canvas, const ui::Input& input, const ui::Button& button,
                std::string_view title, float scale, float pixel) {
    const bool highlighted = button.id == input.focused() || button.id == input.hovered();
    if (highlighted || button.id == input.pressed()) {
        (void)canvas.quad(button.rect, button.id == input.pressed() ? background : panel, button.clip);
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
    MenuResult result = MenuResult::unchanged;
    if (action.kind == ui::ActionKind::back) {
        result = menu_.dispatch(Command::back);
    } else if (action.kind == ui::ActionKind::activate) {
        result = menu_.dispatch(static_cast<Command>(action.id));
    }
    if (result == MenuResult::changed) input_.setButtons({});
    return result == MenuResult::quit;
}

void UiScreen::requestClose() {
    input_.apply({ui::EventKind::cancel});
    if (menu_.dispatch(Command::exit) == MenuResult::changed) input_.setButtons({});
}

void UiScreen::paint(ui::Canvas& canvas, Rect viewport) {
    const Rect safe = ui::safeArea(viewport, insets_);
    (void)canvas.quad(viewport, background, viewport);
    const float pixel = std::max(1.0f, std::round(scale_ * textScale_ * 2));
    const float row = std::max(48*scale_, 17*pixel);
    const float gap = 8*scale_;
    const float width = std::min(safe.width - 16*scale_, 460*scale_);
    if (width <= 0 || safe.height <= 0) {
        input_.setButtons({});
        return;
    }
    const float x = std::clamp(viewport.x + (viewport.width-width)/2, safe.x, safe.x + safe.width - width);
    const float group = row*3+gap*2;
    const float y = std::max(safe.y + 8*scale_, std::min(viewport.y + (viewport.height-group)/2, safe.y+safe.height-group));
    if (menu_.page() == Page::main) {
        const float headingPixel = std::max(pixel, std::round(scale_ * textScale_ * 3));
        const float headingY = std::max(safe.y, std::min(safe.y+safe.height*0.17f-4*headingPixel, y-9*headingPixel));
        ui::drawText(canvas, "HORIZON", ui::intersection({x,headingY,width,8*headingPixel},safe),
                     headingPixel,text,true);
        const std::array<ui::Button, 3> buttons{{
            {id(Command::raid),{x,y,width,row},safe},
            {id(Command::character),{x,y+row+gap,width,row},safe},
            {id(Command::exit),{x,y+2*(row+gap),width,row},safe},
        }};
        if (!menu_.confirmingExit()) input_.setButtons(buttons, id(menu_.preferredFocus()));
        drawButton(canvas, input_, buttons[0], "ВЫХОД В РЕЙД", scale_, pixel);
        drawButton(canvas, input_, buttons[1], "ПЕРСОНАЖ", scale_, pixel);
        drawButton(canvas, input_, buttons[2], "ВЫХОД ИЗ ИГРЫ", scale_, pixel);
    } else {
        const bool raid = menu_.page() == Page::raid;
        const Rect copy = ui::intersection({x,y,width,row*2},safe);
        ui::drawText(canvas, raid ? "ВЫХОД В РЕЙД\nРЕЙД ПОКА НЕДОСТУПЕН" : "ПЕРСОНАЖ\nСНАРЯЖЕНИЕ ГОТОВИТСЯ",
                     copy,pixel,text,true);
        const float actionsY = std::max(y + row, safe.y + safe.height - 2*row - 2*gap);
        const std::array<ui::Button, 2> buttons{{
            {id(Command::back),{x,actionsY,width,row},safe},
            {id(Command::character),{x,actionsY+row+gap,width,row},safe,raid},
        }};
        const std::span routes{buttons.data(), raid ? std::size_t{2} : std::size_t{1}};
        if (!menu_.confirmingExit()) input_.setButtons(routes, id(Command::back));
        drawButton(canvas,input_,buttons[0],"НАЗАД",scale_,pixel);
        if (raid) drawButton(canvas,input_,buttons[1],"К ПЕРСОНАЖУ",scale_,pixel);
    }

    if (menu_.confirmingExit()) {
        (void)canvas.quad(viewport,{0,0,0,0.55f},viewport);
        (void)canvas.quad({x,y,width,group},panel,safe);
        ui::drawText(canvas,"ВЫЙТИ ИЗ ИГРЫ?",ui::intersection({x+8*scale_,y+12*scale_,width-16*scale_,row},safe),
                     pixel,text,true);
        const std::array<ui::Button, 2> buttons{{
            {id(Command::stay),{x+8*scale_,y+row+gap,width-16*scale_,row},safe},
            {id(Command::quit),{x+8*scale_,y+2*(row+gap),width-16*scale_,row},safe},
        }};
        input_.setButtons(buttons, id(Command::stay));
        drawButton(canvas,input_,buttons[0],"ВЕРНУТЬСЯ",scale_,pixel);
        drawButton(canvas,input_,buttons[1],"ВЫЙТИ ИЗ ИГРЫ",scale_,pixel);
    }
}

void UiScreen::render(void* context, ui::Canvas& canvas, Rect viewport) {
    static_cast<UiScreen*>(context)->paint(canvas, viewport);
}

} // namespace horizon::app
