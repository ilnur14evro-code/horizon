#include "menu_flow.hpp"

#include <cstdlib>

namespace {
void require(bool ok) {
    if (!ok) std::abort();
}
} // namespace

int main() {
    using namespace horizon::app;
    MenuFlow flow;
    require(flow.preferredFocus() == Command::character);
    require(flow.dispatch(Command::raid) == MenuResult::changed && flow.page() == Page::raid);
    require(flow.dispatch(Command::character) == MenuResult::changed && flow.page() == Page::character);
    require(flow.dispatch(Command::back) == MenuResult::changed && flow.page() == Page::raid);
    require(flow.dispatch(Command::back) == MenuResult::changed && flow.page() == Page::main);
    require(flow.preferredFocus() == Command::raid);
    require(flow.dispatch(Command::exit) == MenuResult::changed && flow.confirmingExit());
    require(flow.dispatch(Command::raid) == MenuResult::unchanged);
    require(flow.dispatch(Command::stay) == MenuResult::changed && !flow.confirmingExit());
    require(flow.preferredFocus() == Command::exit);
    require(flow.dispatch(Command::back) == MenuResult::changed && flow.confirmingExit());
    require(flow.dispatch(Command::quit) == MenuResult::quit);
}
