#include "ui_input.hpp"

#include <algorithm>
#include <cmath>

namespace horizon::ui {

Rect safeArea(Rect r, Insets i) {
    const auto inset = [](float edge) { return std::isfinite(edge) ? std::max(0.0f, edge) : 0.0f; };
    const float left = std::min(inset(i.left), std::max(0.0f, r.width));
    const float top = std::min(inset(i.top), std::max(0.0f, r.height));
    return {r.x + left, r.y + top, std::max(0.0f, r.width - left - inset(i.right)),
            std::max(0.0f, r.height - top - inset(i.bottom))};
}

Rect intersection(Rect a, Rect b) {
    const float x = std::max(a.x, b.x);
    const float y = std::max(a.y, b.y);
    return {x, y, std::max(0.0f, std::min(a.x + a.width, b.x + b.width) - x),
            std::max(0.0f, std::min(a.y + a.height, b.y + b.height) - y)};
}

bool contains(Rect r, float x, float y) {
    return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}

ControlId Input::hit(float x, float y) const {
    for (std::size_t i = count_; i > 0; --i) {
        const auto& b = buttons_[i - 1];
        if (contains(intersection(b.rect, b.clip), x, y)) {
            return b.enabled ? b.id : 0;
        }
    }
    return 0;
}

void Input::setButtons(std::span<const Button> buttons, ControlId defaultFocus) {
    const auto end = buttons_.begin() + static_cast<std::ptrdiff_t>(count_);
    const auto old = std::find_if(buttons_.begin(), end, [this](const Button& b) { return b.id == capture_; });
    const auto next = std::find_if(buttons.begin(), buttons.end(), [this](const Button& b) { return b.id == capture_; });
    const auto equals = [](Rect a, Rect b) {
        return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
    };
    if (capture_ && (old == end || next == buttons.end() || !next->enabled ||
        !equals(old->rect, next->rect) || !equals(old->clip, next->clip))) {
        capture_ = 0;
    }
    count_ = std::min(buttons_.size(), buttons.size());
    std::copy_n(buttons.begin(), count_, buttons_.begin());
    const auto available = [&](ControlId id) {
        return id != 0 && std::any_of(buttons_.begin(), buttons_.begin() + static_cast<std::ptrdiff_t>(count_),
            [id](const Button& b) {
                const Rect hit = intersection(b.rect, b.clip);
                return b.id == id && b.enabled && hit.width > 0 && hit.height > 0;
            });
    };
    if (!available(focus_)) {
        focus_ = available(defaultFocus) ? defaultFocus : 0;
        if (!focus_) {
            traverse(1);
        }
    }
    if (!available(hover_)) {
        hover_ = 0;
    }
}

void Input::traverse(int direction) {
    if (!count_) {
        focus_ = 0;
        return;
    }
    const int count = static_cast<int>(count_);
    int current = direction > 0 ? count - 1 : 0;
    for (int i = 0; i < count; ++i) {
        if (buttons_[static_cast<std::size_t>(i)].id == focus_) {
            current = i;
            break;
        }
    }
    for (int i = 0; i < count; ++i) {
        current = (current + direction + count) % count;
        const auto& b = buttons_[static_cast<std::size_t>(current)];
        const Rect hit = intersection(b.rect, b.clip);
        if (b.id && b.enabled && hit.width > 0 && hit.height > 0) {
            focus_ = b.id;
            return;
        }
    }
    focus_ = 0;
}

Action Input::apply(Event e) {
    switch (e.kind) {
    case EventKind::cancel:
        capture_ = hover_ = 0;
        break;
    case EventKind::move:
        if (!e.touch) {
            hover_ = hit(e.x, e.y);
        }
        break;
    case EventKind::down:
        if (!capture_) {
            capture_ = hit(e.x, e.y);
            pointer_ = e.pointer;
            if (capture_) {
                focus_ = capture_;
            }
        }
        break;
    case EventKind::up:
        if (capture_ && pointer_ == e.pointer) {
            const auto prior = capture_;
            capture_ = 0;
            if (prior == hit(e.x, e.y)) {
                return {ActionKind::activate, prior};
            }
        }
        break;
    case EventKind::next:
        traverse(1);
        break;
    case EventKind::previous:
        traverse(-1);
        break;
    case EventKind::activate:
        if (focus_) {
            return {ActionKind::activate, focus_};
        }
        break;
    case EventKind::back:
        if (capture_) {
            capture_ = 0;
        } else {
            return {ActionKind::back};
        }
        break;
    case EventKind::scroll:
        return {ActionKind::scroll, hit(e.x, e.y), e.wheel};
    }
    return {};
}

} // namespace horizon::ui
