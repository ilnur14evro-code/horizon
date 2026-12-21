#pragma once

#include <cstdint>

namespace horizon::app {

enum class Page { main, raid, character, settings };
enum class Command : std::uint32_t { raid = 1, character, exit, back, stay, quit, settings, scaleUi, scaleText, motion, defaults, apply, discard };
enum class MenuResult { unchanged, changed, quit };

class MenuFlow {
public:
    MenuResult dispatch(Command command);
    Page page() const noexcept { return page_; }
    bool confirmingExit() const noexcept { return confirming_; }
    Command preferredFocus() const noexcept { return focus_; }

private:
    Page page_ = Page::main;
    Page returnPage_ = Page::main;
    Command focus_ = Command::character;
    bool confirming_ = false;
};

} // namespace horizon::app
