#include "settings.hpp"

#include <cstdlib>

namespace {
void require(bool ok) {
    if (!ok) std::abort();
}
} // namespace

int main() {
    horizon::app::SettingsSession s;
    s.open();
    require(!s.dirty());
    s.cycleInterface();
    s.cycleText();
    s.toggleMotion();
    require(s.draft().interfacePercent == 125 && s.draft().textPercent == 125 && s.draft().reducedMotion);
    require(s.applied() == horizon::app::Settings{});
    s.apply();
    require(!s.dirty() && s.applied().reducedMotion);
    s.defaults();
    require(s.dirty());
    s.discard();
    require(!s.dirty() && s.draft().interfacePercent == 125);
    s.open();
    s.defaults();
    s.apply();
    require(s.applied() == horizon::app::Settings{});
}
