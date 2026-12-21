#pragma once

namespace horizon::app {

struct Settings {
    int interfacePercent = 100;
    int textPercent = 100;
    bool reducedMotion = false;
    bool operator==(const Settings&) const = default;
};

class SettingsSession {
public:
    static bool valid(Settings settings) noexcept;
    void restore(Settings settings);
    void open();
    void cycleInterface();
    void cycleText();
    void toggleMotion();
    void defaults();
    void discard();
    void apply();
    bool dirty() const { return !(draft_ == applied_); }
    const Settings& draft() const { return draft_; }
    const Settings& applied() const { return applied_; }

private:
    Settings applied_{};
    Settings draft_{};
};

} // namespace horizon::app
