#pragma once

#include "canvas.hpp"

#include <array>
#include <cstdint>
#include <span>

namespace horizon::ui {

using ControlId = std::uint32_t;
enum class EventKind { move, down, up, cancel, next, previous, activate, back, scroll };
struct Event {
    EventKind kind;
    int pointer = 0;
    float x = 0;
    float y = 0;
    bool touch = false;
    float wheel = 0;
};

struct Insets {
    float left, top, right, bottom;
};

struct Button {
    ControlId id;
    Rect rect;
    Rect clip;
    bool enabled = true;
};

enum class ActionKind { none, activate, back, scroll };
struct Action {
    ActionKind kind = ActionKind::none;
    ControlId id = 0;
    float amount = 0;
};

Rect safeArea(Rect viewport, Insets insets);
Rect intersection(Rect a, Rect b);
bool contains(Rect rect, float x, float y);

class Input {
public:
    void setButtons(std::span<const Button> buttons, ControlId defaultFocus = 0);
    Action apply(Event event);
    ControlId focused() const noexcept { return focus_; }
    ControlId hovered() const noexcept { return hover_; }
    ControlId pressed() const noexcept { return capture_; }

private:
    ControlId hit(float x, float y) const;
    void traverse(int direction);

    std::array<Button, 128> buttons_{};
    std::size_t count_ = 0;
    ControlId focus_ = 0;
    ControlId hover_ = 0;
    ControlId capture_ = 0;
    int pointer_ = 0;
};

} // namespace horizon::ui
