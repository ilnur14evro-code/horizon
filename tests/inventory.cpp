#include "inventory.hpp"

#include <cstdlib>

namespace {
void require(bool ok) {
    if (!ok) std::abort();
}
} // namespace

int main() {
    using namespace horizon::app;
    Inventory empty;
    require(empty.items().empty() && empty.grid(stashGrid)->width == 10);
    auto i = Inventory::sample();
    auto r = i.revision();
    require(i.items().size() == 6);
    require(i.move(3,{stashGrid,9,29,true},r) == TransferError::bounds);
    require(i.move(3,{stashGrid,0,0,false},r) == TransferError::occupied);
    require(i.move(3,{firstNested+4,0,0,false},r) == TransferError::cycle);
    require(i.erase(3,r) == TransferError::occupied);
    require(i.move(3,{stashGrid,2,7,true},r) == TransferError::none);
    require(i.at(stashGrid,4,8)->id == 3 && i.get(4)->position.grid == firstNested+3);
    require(i.move(1,{pocketGrid,0,0,false},r) == TransferError::stale);
    r = i.revision();
    require(i.split(1,3,{pocketGrid,0,0,false},r) == TransferError::none);
    const auto split = i.at(pocketGrid,0,0)->id;
    require(i.get(split)->quantity == 3 && i.get(1)->quantity == 7);
    require(i.merge(split,1,3,i.revision()) == TransferError::none && i.get(1)->quantity == 10 && !i.get(split));
    require(i.setPinned(1,true,i.revision()) == TransferError::none);
    require(i.quickMove(1,pocketGrid,i.revision()) == TransferError::pinned);
    require(i.setPinned(1,false,i.revision()) == TransferError::none);
    require(i.quickMove(1,pocketGrid,i.revision()) == TransferError::none);
    require(i.quickMove(2,pocketGrid,i.revision()) == TransferError::none);
    require(i.at(pocketGrid,0,0)->quantity == 13 && !i.get(2));
    require(i.move(5,{firstEquipment+static_cast<GridId>(ItemKind::armor),0,0,false},i.revision()) == TransferError::category);
    require(i.move(5,{firstEquipment+static_cast<GridId>(ItemKind::head),0,0,false},i.revision()) == TransferError::none);
}
