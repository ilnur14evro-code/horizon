#include "inventory_screen.hpp"

#include <cstdlib>

namespace {
void require(bool ok) {
    if (!ok) std::abort();
}
} // namespace

int main() {
    using namespace horizon;
    app::InventoryScreen screen;
    ui::Canvas canvas;
    ui::Input input;
    const ui::Rect viewport{0,0,1100,640};
    canvas.begin(viewport);
    screen.paint(canvas,input,viewport,1,2);
    require(!canvas.vertices().empty() && !screen.modal());
    const auto revision = screen.inventory().revision();
    require(screen.pointer({ui::EventKind::down,5,620,90,true}));
    screen.pointer({ui::EventKind::cancel});
    require(!screen.pointer({ui::EventKind::up,5,700,140,true}));
    require(screen.inventory().revision() == revision);
    const ui::Rect compact{0,0,640,390};
    canvas.begin(compact);
    screen.paint(canvas,input,compact,1,2);
    require(!canvas.vertices().empty() && screen.inventory().revision() == revision);
}
