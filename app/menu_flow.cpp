#include "menu_flow.hpp"

namespace horizon::app {

MenuResult MenuFlow::dispatch(Command command) {
    if (confirming_) {
        if (command == Command::quit) return MenuResult::quit;
        if (command == Command::stay || command == Command::back) {
            confirming_ = false;
            return MenuResult::changed;
        }
        return MenuResult::unchanged;
    }
    if (command == Command::exit || (command == Command::back && page_ == Page::main)) {
        if (command == Command::exit && page_ == Page::main) focus_ = Command::exit;
        confirming_ = true;
        return MenuResult::changed;
    }
    if (command == Command::back && page_ != Page::main) {
        if (page_ == Page::character && returnPage_ == Page::raid) {
            page_ = Page::raid;
        } else {
            page_ = Page::main;
        }
        return MenuResult::changed;
    }
    if (page_ == Page::main && command == Command::settings) {
        focus_ = command;
        page_ = Page::settings;
        return MenuResult::changed;
    }
    if (page_ == Page::main && command == Command::raid) {
        focus_ = command;
        page_ = Page::raid;
        return MenuResult::changed;
    }
    if ((page_ == Page::main || page_ == Page::raid) && command == Command::character) {
        if (page_ == Page::main) focus_ = command;
        returnPage_ = page_;
        page_ = Page::character;
        return MenuResult::changed;
    }
    return MenuResult::unchanged;
}

} // namespace horizon::app
