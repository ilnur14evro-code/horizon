#include "settings.hpp"

namespace horizon::app {
namespace {
int nextScale(int current) {
    switch (current) {
    case 100: return 125;
    case 125: return 150;
    case 150: return 200;
    default: return 100;
    }
}
} // namespace

bool SettingsSession::valid(Settings value) noexcept {
    const auto permitted = [](int v) { return v==100 || v==125 || v==150 || v==200; };
    return permitted(value.interfacePercent) && permitted(value.textPercent);
}

void SettingsSession::restore(Settings value) {
    if (valid(value)) draft_ = applied_ = value;
}

void SettingsSession::open() { draft_ = applied_; }
void SettingsSession::cycleInterface() { draft_.interfacePercent = nextScale(draft_.interfacePercent); }
void SettingsSession::cycleText() { draft_.textPercent = nextScale(draft_.textPercent); }
void SettingsSession::toggleMotion() { draft_.reducedMotion = !draft_.reducedMotion; }
void SettingsSession::defaults() { draft_ = {}; }
void SettingsSession::discard() { draft_ = applied_; }
void SettingsSession::apply() { applied_ = draft_; }

} // namespace horizon::app
