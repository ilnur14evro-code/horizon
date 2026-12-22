#pragma once

#include "ui_input.hpp"
#include "menu_flow.hpp"
#include "settings.hpp"
#include "inventory_screen.hpp"
#include "save.hpp"

#include <chrono>

namespace horizon::app {

class UiScreen {
public:
    explicit UiScreen(std::filesystem::path profilePath);
    void metrics(float dpiScale, ui::Insets insets, float textScale = 1);
    bool event(ui::Event event);
    void requestClose();
    void paint(ui::Canvas& canvas, ui::Rect viewport);
    static void render(void* context, ui::Canvas& canvas, ui::Rect viewport);

private:
    bool applyEvent(ui::Event event);
    bool writeProfile();
    SaveStore store_;
    bool writable_ = true;
    bool needsSave_ = false;
    std::string_view saveNotice_;
    ui::Input input_;
    ui::Insets insets_{};
    float scale_ = 1;
    float textScale_ = 1;
    MenuFlow menu_;
    SettingsSession settings_;
    InventoryScreen inventory_;
    bool discardSettings_ = false;
    ui::ControlId animatedFocus_ = 0;
    std::chrono::steady_clock::time_point focusChange_{};
};

} // namespace horizon::app
