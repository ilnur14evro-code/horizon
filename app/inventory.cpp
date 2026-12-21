#include "inventory.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace horizon::app {
namespace {

constexpr std::array types{
    ItemType{ItemKind::supply,1,1,20,false,"РАСХОДНИК"},
    ItemType{ItemKind::caseItem,2,3,1,true,"КЕЙС"},
    ItemType{ItemKind::head,2,2,1,false,"ГОЛОВНОЙ УБОР"},
    ItemType{ItemKind::armor,2,3,1,true,"БРОНЯ"},
    ItemType{ItemKind::primary,4,2,1,true,"СНАРЯЖЕНИЕ 1"},
    ItemType{ItemKind::secondary,2,1,1,true,"СНАРЯЖЕНИЕ 2"},
    ItemType{ItemKind::rig,2,2,1,true,"РАЗГРУЗКА"},
    ItemType{ItemKind::bag,3,3,1,true,"РЮКЗАК"},
    ItemType{ItemKind::secure,2,2,1,false,"КОНТЕЙНЕР"},
};

bool container(ItemKind kind) {
    return kind == ItemKind::caseItem || kind == ItemKind::rig || kind == ItemKind::bag || kind == ItemKind::secure;
}

bool overlaps(int a, int aWidth, int b, int bWidth) {
    return a < b+bWidth && b < a+aWidth;
}

} // namespace

const ItemType* type(ItemTypeId id) noexcept {
    const auto index = static_cast<std::size_t>(id);
    return index < types.size() ? &types[index] : nullptr;
}

Inventory::Inventory() {
    grids_ = {{stashGrid,0,10,30,{}},{pocketGrid,0,4,1,{}}};
    for (const auto& specification : types) {
        if (specification.kind != ItemKind::caseItem && specification.kind != ItemKind::supply) {
            const auto index = static_cast<GridId>(specification.kind);
            grids_.push_back({firstEquipment+index,0,specification.width,specification.height,specification.kind});
        }
    }
}

Inventory Inventory::sample() {
    Inventory inventory;
    (void)inventory.add({1,ItemTypeId::supplies,{stashGrid,0,0,false},10});
    (void)inventory.add({2,ItemTypeId::supplies,{stashGrid,1,0,false},3});
    (void)inventory.add({3,ItemTypeId::caseItem,{stashGrid,3,1,false},1});
    (void)inventory.add({4,ItemTypeId::caseItem,{firstNested+3,0,0,false},1});
    (void)inventory.add({5,ItemTypeId::head,{stashGrid,0,2,false},1});
    (void)inventory.add({6,ItemTypeId::bag,{stashGrid,6,0,false},1});
    return inventory;
}

std::optional<Inventory> Inventory::restore(std::span<const Item> items, Revision revision, ItemId nextId) {
    if (items.size() > maxItems || !revision || revision == std::numeric_limits<Revision>::max()
        || !nextId || nextId >= std::numeric_limits<ItemId>::max()-firstNested) return std::nullopt;
    Inventory result;
    result.revision_ = revision;
    result.nextId_ = nextId;
    for (const auto& item : items) {
        const auto* t = type(item.type);
        if (!t || !item.id || item.id >= nextId || result.get(item.id)
            || !item.quantity || item.quantity > t->stackLimit
            || (item.pinned && item.position.grid != stashGrid)) return std::nullopt;
        result.items_.push_back(item);
        if (container(t->kind)) result.grids_.push_back({firstNested+item.id,item.id,4,4,{}});
    }
    if (result.checkTree() != TransferError::none) return std::nullopt;
    return result;
}

const Item* Inventory::get(ItemId id) const noexcept {
    const auto item = std::find_if(items_.begin(),items_.end(),[id](const Item& i){ return i.id == id; });
    return item != items_.end() ? &*item : nullptr;
}

Item* Inventory::writable(ItemId id) noexcept {
    const auto item = std::find_if(items_.begin(),items_.end(),[id](const Item& i){ return i.id == id; });
    return item != items_.end() ? &*item : nullptr;
}

const Grid* Inventory::grid(GridId id) const noexcept {
    const auto cell = std::find_if(grids_.begin(),grids_.end(),[id](const Grid& g){ return g.id == id; });
    return cell != grids_.end() ? &*cell : nullptr;
}

int Inventory::footprintWidth(const Item& item) const noexcept {
    const auto* t = type(item.type);
    if (!t) return 0;
    return item.position.rotated ? t->height : t->width;
}
int Inventory::footprintHeight(const Item& item) const noexcept {
    const auto* t = type(item.type);
    if (!t) return 0;
    return item.position.rotated ? t->width : t->height;
}

const Item* Inventory::at(GridId id, int x, int y) const noexcept {
    const auto found = std::find_if(items_.begin(),items_.end(),[&](const Item& item) {
        return item.position.grid == id && x >= item.position.x && y >= item.position.y
            && x < item.position.x+footprintWidth(item) && y < item.position.y+footprintHeight(item);
    });
    return found == items_.end() ? nullptr : &*found;
}

TransferError Inventory::placement(const Item& item, Position target, ItemId ignore) const {
    const auto* t = type(item.type);
    const auto* g = grid(target.grid);
    if (!g || !t) return TransferError::missing;
    if (target.rotated && !t->rotates) return TransferError::rotation;
    if (g->accepts && (*g->accepts != t->kind || target.x != 0 || target.y != 0)) return TransferError::category;
    const int w = target.rotated ? t->height : t->width;
    const int h = target.rotated ? t->width : t->height;
    if (target.x<0 || target.y<0 || target.x>g->width-w || target.y>g->height-h) return TransferError::bounds;
    unsigned level = 0;
    for (const Grid* current = g; current && current->owner;) {
        if (current->owner == item.id) return TransferError::cycle;
        if (++level > maxDepth) return TransferError::depth;
        const auto* owner = get(current->owner);
        if (!owner) return TransferError::missing;
        current = grid(owner->position.grid);
        if (!current) return TransferError::missing;
    }

    if (level >= maxDepth && container(t->kind)) return TransferError::depth;

    for (const auto& other : items_) {
        if (other.id == ignore || other.position.grid != g->id) continue;
        if (g->accepts || (overlaps(target.x,w,other.position.x,footprintWidth(other))
                          && overlaps(target.y,h,other.position.y,footprintHeight(other)))) {
            return TransferError::occupied;
        }
    }
    return TransferError::none;
}

TransferError Inventory::checkTree() const {
    for (const auto& item : items_) {
        const auto result = placement(item,item.position,item.id);
        if (result != TransferError::none) return result;
    }
    return TransferError::none;
}

TransferError Inventory::add(Item item) {
    const auto* t = type(item.type);
    if (!t || !item.id || item.id >= std::numeric_limits<ItemId>::max()-firstNested || get(item.id)) return TransferError::missing;
    if (items_.size() == maxItems) return TransferError::full;
    if (!item.quantity || item.quantity > t->stackLimit) return TransferError::invalidQuantity;
    const auto result = placement(item,item.position,0);
    if (result != TransferError::none) return result;
    items_.push_back(item);
    if (container(t->kind)) grids_.push_back({firstNested+item.id,item.id,4,4,{}});
    nextId_ = std::max(nextId_,item.id+1);
    return TransferError::none;
}

TransferError Inventory::preview(ItemId id, Position position) const {
    const auto* item = get(id);
    if (!item) return TransferError::missing;
    if (item->pinned) return TransferError::pinned;
    const auto result = placement(*item,position,id);
    if (result != TransferError::none) return result;
    if (container(type(item->type)->kind)) {
        auto draft = *this;
        draft.writable(id)->position = position;
        return draft.checkTree();
    }
    return TransferError::none;
}

TransferError Inventory::move(ItemId id, Position position, Revision revision) {
    if (revision != revision_) return TransferError::stale;
    const auto result = preview(id,position);
    if (result != TransferError::none) return result;
    auto* item = writable(id);
    if (item->position != position) {
        item->position = position;
        changed();
    }
    return TransferError::none;
}

TransferError Inventory::split(ItemId id, unsigned count, Position position, Revision revision) {
    if (revision != revision_) return TransferError::stale;
    const auto* item = get(id);
    if (!item) return TransferError::missing;
    if (item->pinned) return TransferError::pinned;
    if (!count || count >= item->quantity) return TransferError::invalidQuantity;
    const auto result = add({nextId_,item->type,position,count,false,item->favorite});
    if (result != TransferError::none) return result;
    writable(id)->quantity -= count;
    changed();
    return TransferError::none;
}

TransferError Inventory::merge(ItemId source, ItemId target, unsigned count, Revision revision) {
    if (revision != revision_) return TransferError::stale;
    auto* a = writable(source);
    auto* b = writable(target);
    if (!a || !b || a == b) return TransferError::missing;
    if (a->pinned || b->pinned) return TransferError::pinned;
    if (a->type != b->type || a->favorite != b->favorite) return TransferError::category;
    if (!count || count > a->quantity || count > type(b->type)->stackLimit-b->quantity)
        return TransferError::invalidQuantity;
    a->quantity -= count;
    b->quantity += count;
    if (!a->quantity) std::erase_if(items_,[source](const Item& item){ return item.id == source; });
    changed();
    return TransferError::none;
}

std::optional<Position> Inventory::firstFit(ItemId id, GridId target, bool rotated) const {
    const auto* g = grid(target);
    if (!g || !get(id)) return std::nullopt;
    for (int y=0;y<g->height;++y) {
        for (int x=0;x<g->width;++x) {
            const Position p{target,x,y,rotated};
            if (preview(id,p) == TransferError::none) return p;
        }
    }
    return std::nullopt;
}

TransferError Inventory::quickMove(ItemId id, GridId target, Revision revision) {
    if (revision != revision_) return TransferError::stale;
    const auto* source = get(id);
    if (!source || !grid(target)) return TransferError::missing;
    if (source->pinned) return TransferError::pinned;
    if (source->position.grid == target) return TransferError::none;
    const auto moves = items_;
    auto draft = *this;
    for (const auto& item : moves) {
        const auto* remaining = draft.get(id);
        if (!remaining) break;
        if (item.position.grid != target || item.type != source->type || item.favorite != source->favorite || item.pinned) continue;
        const auto count = std::min(type(item.type)->stackLimit-item.quantity,remaining->quantity);
        if (count) (void)draft.merge(id,item.id,count,draft.revision());
    }
    if (draft.get(id)) {
        const auto position = draft.firstFit(id,target,source->position.rotated);
        if (!position) return TransferError::full;
        const auto result = draft.move(id,*position,draft.revision());
        if (result != TransferError::none) return result;
    }
    draft.revision_ = revision_+1;
    *this = std::move(draft);
    return TransferError::none;
}

TransferError Inventory::sort(GridId target, Revision revision) {
    if (revision != revision_) return TransferError::stale;
    const auto* destination = grid(target);
    if (!destination) return TransferError::missing;
    if (destination->accepts) return TransferError::category;
    std::vector<Item> pending;
    auto draft = *this;
    for (const auto& item : items_) {
        if (item.position.grid == target && !item.pinned) {
            pending.push_back(item);
        }
    }
    std::erase_if(draft.items_,[target](const Item& item){ return item.position.grid == target && !item.pinned; });
    std::sort(pending.begin(),pending.end(),[](const Item& a,const Item& b){
        if (a.type != b.type) return a.type < b.type;
        return a.id < b.id;
    });
    for (auto item : pending) {
        bool placed = false;
        for (int y=0;y<destination->height && !placed;++y) {
            for (int x=0;x<destination->width && !placed;++x) {
                const Position p{target,x,y,item.position.rotated};
                if (draft.placement(item,p,0) == TransferError::none) {
                    item.position = p;
                    draft.items_.push_back(item);
                    placed = true;
                }
            }
        }
        if (!placed) return TransferError::full;
    }
    const auto valid = draft.checkTree();
    if (valid != TransferError::none) return valid;
    draft.changed();
    *this = std::move(draft);
    return TransferError::none;
}

TransferError Inventory::setPinned(ItemId id, bool pinned, Revision revision) {
    if (revision != revision_) return TransferError::stale;
    auto* item = writable(id);
    if (!item) return TransferError::missing;
    if (item->position.grid != stashGrid) return TransferError::category;
    if (item->pinned != pinned) {
        item->pinned = pinned;
        changed();
    }
    return TransferError::none;
}

TransferError Inventory::setFavorite(ItemId id, bool favorite, Revision revision) {
    if (revision != revision_) return TransferError::stale;
    auto* item = writable(id);
    if (!item) return TransferError::missing;
    if (item->favorite != favorite) {
        item->favorite = favorite;
        changed();
    }
    return TransferError::none;
}

TransferError Inventory::erase(ItemId id, Revision revision) {
    if (revision != revision_) return TransferError::stale;
    const auto* item = get(id);
    if (!item) return TransferError::missing;
    if (item->pinned) return TransferError::pinned;
    const auto nested = firstNested+id;
    if (std::any_of(items_.begin(),items_.end(),[nested](const Item& child){ return child.position.grid == nested; }))
        return TransferError::occupied;
    std::erase_if(items_,[id](const Item& candidate){ return candidate.id == id; });
    std::erase_if(grids_,[id](const Grid& candidate){ return candidate.owner == id; });
    changed();
    return TransferError::none;
}

} // namespace horizon::app
