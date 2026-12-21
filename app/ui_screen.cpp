#include "ui_screen.hpp"
#include "ui_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>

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
                std::string_view title, float scale, float pixel, float focusOpacity = 1) {
    const bool highlighted = button.id == input.focused() || button.id == input.hovered();
    if (highlighted || button.id == input.pressed()) {
        auto fill = button.id == input.pressed() ? background : panel;
        if (button.id == input.focused()) fill.alpha = 0.6f + 0.4f * focusOpacity;
        (void)canvas.quad(button.rect, fill, button.clip);
        (void)canvas.quad({button.rect.x, button.rect.y, 2*scale, button.rect.height}, brass, button.clip);
    }
    const auto label = ui::intersection(button.rect, button.clip);
    ui::drawText(canvas, title, {label.x + 6*scale, label.y+(label.height-16*pixel)/2, label.width-12*scale, std::min(label.height, 16*pixel)},
                 pixel, text, true);
}

} // namespace

UiScreen::UiScreen(std::filesystem::path profilePath) : store_(std::move(profilePath)) {
    auto loaded = store_.load();
    if (loaded.profile) {
        inventory_.restore(std::move(loaded.profile->inventory));
        settings_.restore(loaded.profile->settings);
        if (loaded.status == LoadError::recovered) {
            saveNotice_ = "КОПИЯ ВОССТАНОВЛЕНА";
            needsSave_ = true;
            writeProfile();
        }
    } else if (loaded.status == LoadError::missing) {
        needsSave_ = true;
        writeProfile();
    } else {
        writable_ = false;
        saveNotice_ = "ПРОФИЛЬ НЕДОСТУПЕН";
    }
}

bool UiScreen::writeProfile() {
    if (!writable_) return false;
    if (!store_.write({inventory_.inventory(),settings_.applied()})) {
        saveNotice_ = "ОШИБКА ЗАПИСИ ПРОФИЛЯ";
        return false;
    }
    needsSave_ = false;
    if (saveNotice_ != "КОПИЯ ВОССТАНОВЛЕНА") saveNotice_ = {};
    return true;
}

bool UiScreen::event(ui::Event event) {
    const auto revision = inventory_.inventory().revision();
    const auto applied = settings_.applied();
    if (!writable_ && menu_.page() == Page::character && !menu_.confirmingExit()
        && event.kind != ui::EventKind::back && event.kind != ui::EventKind::cancel) return false;
    const bool quit = applyEvent(event);
    if (revision != inventory_.inventory().revision() || applied != settings_.applied()) {
        needsSave_ = true;
        writeProfile();
    }
    if (quit && needsSave_ && !writeProfile()) return false;
    return quit;
}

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

bool UiScreen::applyEvent(ui::Event event) {
    const bool character = menu_.page() == Page::character && !menu_.confirmingExit();
    if (character && inventory_.pointer(event)) return false;
    const auto action = input_.apply(event);
    if (character && ((action.kind == ui::ActionKind::back && inventory_.back()) ||
        (action.kind == ui::ActionKind::activate && inventory_.command(action.id)))) return false;
    if (action.kind != ui::ActionKind::back && action.kind != ui::ActionKind::activate) return false;
    const auto command = action.kind == ui::ActionKind::back ? Command::back : static_cast<Command>(action.id);
    if (menu_.page() == Page::settings && !menu_.confirmingExit()) {
        if (discardSettings_) {
            if (command == Command::discard) {
                settings_.discard();
                menu_.dispatch(Command::back);
            } else if (command != Command::stay && command != Command::back) {
                return false;
            }
            discardSettings_ = false;
            input_.setButtons({});
            return false;
        }
        switch (command) {
        case Command::scaleUi: settings_.cycleInterface(); return false;
        case Command::scaleText: settings_.cycleText(); return false;
        case Command::motion: settings_.toggleMotion(); return false;
        case Command::defaults: settings_.defaults(); return false;
        case Command::apply: settings_.apply(); return false;
        case Command::back:
            if (settings_.dirty()) {
                discardSettings_ = true;
                input_.setButtons({});
                return false;
            }
            break;
        default: break;
        }
    }

    if (command == Command::character && !writable_) return false;
    const auto result = menu_.dispatch(command);
    if (command == Command::settings && result == MenuResult::changed) settings_.open();
    if (result == MenuResult::changed) {
        input_.setButtons({});
        if (menu_.page() != Page::character) inventory_.cancel();
    }
    return result == MenuResult::quit;
}

void UiScreen::requestClose() {
    input_.apply({ui::EventKind::cancel});
    inventory_.cancel();
    if (menu_.dispatch(Command::exit) == MenuResult::changed) input_.setButtons({});
}

void UiScreen::paint(ui::Canvas& canvas, Rect viewport) {
    const Rect safe = ui::safeArea(viewport, insets_);
    (void)canvas.quad(viewport, background, viewport);
    const auto& values = menu_.page() == Page::settings ? settings_.draft() : settings_.applied();
    const float unit = scale_ * static_cast<float>(values.interfacePercent) / 100;
    const float requestedPixel = std::round(scale_ * textScale_ * static_cast<float>(values.textPercent) / 50);
    const float pixel = std::max(1.0f,std::min(requestedPixel,std::floor(safe.width/82)));
    const float row = std::max(48*scale_, std::min(std::max(48*unit,17*pixel),(safe.height-16*scale_)/3));
    const float gap = 8*scale_;
    const auto now = std::chrono::steady_clock::now();
    if (animatedFocus_ != input_.focused()) {
        animatedFocus_ = input_.focused();
        focusChange_ = now;
    }
    const float fade = values.reducedMotion ? 1.0f : std::clamp(
        std::chrono::duration<float>(now-focusChange_).count()/0.12f,0.0f,1.0f);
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
        const float settingsWidth = std::min(176*scale_, width);
        const auto corner = Rect{safe.x+safe.width-settingsWidth-8*scale_,safe.y+safe.height-48*scale_,settingsWidth,48*scale_};
        const Rect settingsHit = corner.y > y+group ? corner
            : Rect{x+width-std::min(settingsWidth,width/2),safe.y,std::min(settingsWidth,width/2),48*scale_};
        const std::array<ui::Button, 4> buttons{{
            {id(Command::raid),{x,y,width,row},safe},
            {id(Command::character),{x,y+row+gap,width,row},safe},
            {id(Command::exit),{x,y+2*(row+gap),width,row},safe},
            {id(Command::settings),settingsHit,safe},
        }};
        if (!menu_.confirmingExit()) input_.setButtons(buttons, id(menu_.preferredFocus()));
        drawButton(canvas, input_, buttons[0], "ВЫХОД В РЕЙД", scale_, pixel, fade);
        drawButton(canvas, input_, buttons[1], "ПЕРСОНАЖ", scale_, pixel, fade);
        drawButton(canvas, input_, buttons[2], "ВЫХОД ИЗ ИГРЫ", scale_, pixel, fade);
        drawButton(canvas, input_, buttons[3], "НАСТРОЙКИ", scale_, std::max(1.0f,std::round(scale_)), fade);
    } else if (menu_.page() == Page::settings) {
        const float width2 = std::min(safe.width - 16*scale_, 720*scale_);
        const float left = safe.x+(safe.width-width2)/2;
        const float column = (width2-gap)/2;
        const float buttonHeight = std::max(48*scale_, std::min(17*pixel,70*scale_));
        const float top = safe.y + 44*scale_;
        ui::drawText(canvas, settings_.dirty() ? "НАСТРОЙКИ / ЧЕРНОВИК" : "НАСТРОЙКИ",
                     ui::intersection({left,safe.y+10*scale_,width2,32*scale_},safe),pixel,text,true);
        const std::array<ui::Button, 6> buttons{{
            {id(Command::scaleUi),{left,top,column,buttonHeight},safe},
            {id(Command::scaleText),{left+column+gap,top,column,buttonHeight},safe},
            {id(Command::motion),{left,top+buttonHeight+gap,column,buttonHeight},safe},
            {id(Command::defaults),{left+column+gap,top+buttonHeight+gap,column,buttonHeight},safe},
            {id(Command::back),{left,top+2*(buttonHeight+gap),column,buttonHeight},safe},
            {id(Command::apply),{left+column+gap,top+2*(buttonHeight+gap),column,buttonHeight},safe},
        }};
        if (!menu_.confirmingExit() && !discardSettings_) input_.setButtons(buttons,id(Command::back));
        const auto small = std::max(1.0f, std::min(pixel,std::floor(column/82)));
        drawButton(canvas,input_,buttons[0],"МАСШТАБ: "+std::to_string(values.interfacePercent)+"%",scale_,small,fade);
        drawButton(canvas,input_,buttons[1],"ТЕКСТ: "+std::to_string(values.textPercent)+"%",scale_,small,fade);
        drawButton(canvas,input_,buttons[2],values.reducedMotion?"АНИМАЦИЯ: МЕНЬШЕ":"АНИМАЦИЯ: ОБЫЧНО",scale_,small,fade);
        drawButton(canvas,input_,buttons[3],"ПО УМОЛЧАНИЮ",scale_,small,fade);
        drawButton(canvas,input_,buttons[4],"НАЗАД",scale_,small,fade);
        drawButton(canvas,input_,buttons[5],"ПРИМЕНИТЬ",scale_,small,fade);
        ui::drawText(canvas,"3D И ЗВУК НЕДОСТУПНЫ",ui::intersection({left,top+3*(buttonHeight+gap),width2,32*scale_},safe),
                     small,text,true);
        if (discardSettings_ && !menu_.confirmingExit()) {
            (void)canvas.quad(viewport,{0,0,0,0.55f},viewport);
            const Rect card{left,top,width2,2*buttonHeight+gap};
            (void)canvas.quad(card,panel,safe);
            ui::drawText(canvas,"ОТМЕНИТЬ ИЗМЕНЕНИЯ?",ui::intersection({left,top+8*scale_,width2,buttonHeight},safe),
                         small,text,true);
            const std::array<ui::Button, 2> choices{{
                {id(Command::stay),{left,top+buttonHeight,column,buttonHeight},safe},
                {id(Command::discard),{left+column+gap,top+buttonHeight,column,buttonHeight},safe},
            }};
            input_.setButtons(choices,id(Command::stay));
            drawButton(canvas,input_,choices[0],"ОСТАТЬСЯ",scale_,small);
            drawButton(canvas,input_,choices[1],"ОТМЕНИТЬ",scale_,small);
        }
    } else if (menu_.page() == Page::character) {
        if (!menu_.confirmingExit()) inventory_.paint(canvas,input_,safe,scale_,pixel);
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
    if (!saveNotice_.empty()) {
        const float noticePixel = std::max(1.0f,std::round(scale_));
        const Rect notice{safe.x+8*scale_,safe.y+safe.height-16*scale_,std::max(0.0f,safe.width-16*scale_),16*scale_};
        (void)canvas.quad(notice,background,safe);
        ui::drawText(canvas,saveNotice_,notice,noticePixel,text,true);
    }
}

void UiScreen::render(void* context, ui::Canvas& canvas, Rect viewport) {
    static_cast<UiScreen*>(context)->paint(canvas, viewport);
}

} // namespace horizon::app
