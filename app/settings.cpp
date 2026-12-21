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

void SettingsSession::open() { draft_ = applied_; }
void SettingsSession::cycleInterface() { draft_.interfacePercent = nextScale(draft_.interfacePercent); }
void SettingsSession::cycleText() { draft_.textPercent = nextScale(draft_.textPercent); }
void SettingsSession::toggleMotion() { draft_.reducedMotion = !draft_.reducedMotion; }
void SettingsSession::defaults() { draft_ = {}; }
void SettingsSession::discard() { draft_ = applied_; }
void SettingsSession::apply() { applied_ = draft_; }

} // namespace horizon::app
