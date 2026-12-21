#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace horizon::app {

using ItemId = std::uint32_t;
using GridId = std::uint32_t;
using Revision = std::uint64_t;
inline constexpr GridId stashGrid = 1;
inline constexpr GridId pocketGrid = 2;
inline constexpr GridId firstEquipment = 10;
inline constexpr GridId firstNested = 100;

enum class ItemKind : std::uint8_t { supply, caseItem, head, armor, primary, secondary, rig, bag, secure };
struct ItemType {
    ItemKind kind;
    int width;
    int height;
    unsigned stackLimit;
    bool rotates;
    std::string_view label;
};
enum class ItemTypeId : std::uint8_t { supplies, caseItem, head, armor, primary, secondary, rig, bag, secure };
const ItemType* type(ItemTypeId id) noexcept;

struct Position {
    GridId grid;
    int x;
    int y;
    bool rotated;
    bool operator==(const Position&) const = default;
};

struct Item {
    ItemId id;
    ItemTypeId type;
    Position position;
    unsigned quantity;
    bool pinned = false;
    bool favorite = false;
    bool operator==(const Item&) const = default;
};

struct Grid {
    GridId id;
    ItemId owner; // Zero for a root.
    int width;
    int height;
    std::optional<ItemKind> accepts; // When set, the grid is a typed equipment slot.
};

enum class TransferError {
    none, stale, missing, invalidQuantity, category, rotation, bounds, occupied, pinned, cycle, depth, full
};

class Inventory {
public:
    static constexpr std::size_t maxItems = 256;
    static constexpr unsigned maxDepth = 4;
    Inventory();
    static Inventory sample();
    static std::optional<Inventory> restore(std::span<const Item> items, Revision revision, ItemId nextId);

    std::span<const Item> items() const noexcept { return items_; }
    std::span<const Grid> grids() const noexcept { return grids_; }
    const Item* get(ItemId id) const noexcept;
    const Grid* grid(GridId id) const noexcept;
    Revision revision() const noexcept { return revision_; }
    ItemId nextId() const noexcept { return nextId_; }
    int footprintWidth(const Item& item) const noexcept;
    int footprintHeight(const Item& item) const noexcept;
    const Item* at(GridId grid, int x, int y) const noexcept;

    TransferError preview(ItemId id, Position position) const;
    TransferError move(ItemId id, Position position, Revision revision);
    TransferError split(ItemId id, unsigned quantity, Position position, Revision revision);
    TransferError merge(ItemId source, ItemId destination, unsigned quantity, Revision revision);
    TransferError quickMove(ItemId id, GridId target, Revision revision);
    TransferError sort(GridId grid, Revision revision);
    TransferError setPinned(ItemId id, bool pinned, Revision revision);
    TransferError setFavorite(ItemId id, bool favorite, Revision revision);
    TransferError erase(ItemId id, Revision revision);
    std::optional<Position> firstFit(ItemId id, GridId target, bool rotated = false) const;

private:
    TransferError placement(const Item& source, Position position, ItemId ignore) const;
    TransferError checkTree() const;
    Item* writable(ItemId id) noexcept;
    TransferError add(Item item);
    void changed() noexcept { ++revision_; }

    std::vector<Grid> grids_;
    std::vector<Item> items_;
    Revision revision_ = 1;
    ItemId nextId_ = 1;
};

} // namespace horizon::app
