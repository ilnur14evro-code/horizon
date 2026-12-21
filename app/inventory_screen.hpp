#pragma once

#include "inventory.hpp"
#include "ui_input.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace horizon::app {

class InventoryScreen {
public:
    bool pointer(ui::Event event);
    bool command(ui::ControlId id);
    bool back();
    void restore(Inventory inventory);
    const Inventory& inventory() const noexcept { return inventory_; }
    bool modal() const noexcept { return dialog_ != Dialog::none; }
    void cancel();
    void paint(ui::Canvas& canvas, ui::Input& input, ui::Rect safe, float scale, float pixel);

private:
    struct View {
        GridId grid = 0;
        ui::Rect cells{};
        ui::Rect clip{};
        float cell = 0;
        int first = 0;
    };
    struct Gesture {
        int pointer;
        GridId grid;
        ItemId item;
        float x, y;
        int first;
        bool moved;
    };
    enum class Dialog { none, inspect, remove, split, sort, search };

    void drawGrid(ui::Canvas& canvas, GridId id, ui::Rect view, int& first, float pixel);
    void action(TransferError result);
    std::optional<Position> position(float x,float y) const;
    void activate(Position target, bool fromDrag);
    void choose(ItemId id);

    Inventory inventory_ = Inventory::sample();
    std::array<View, 12> views_{};
    std::size_t viewCount_ = 0;
    std::optional<Gesture> gesture_;
    std::optional<Position> ghost_;
    std::optional<Position> pendingSplit_;
    ItemId selected_ = 0;
    Revision selectedRevision_ = 0;
    GridId stashView_ = stashGrid;
    int stashOffset_ = 0;
    int pocketOffset_ = 0;
    int equipmentOffset_ = 0;
    std::array<int, Inventory::maxDepth+1> nestedScroll_{};
    unsigned level_ = 0;
    unsigned splitCount_ = 1;
    std::string search_;
    std::string searchDraft_;
    bool favoritesOnly_ = false;
    bool compactInventory_ = false;
    bool placing_ = false;
    bool rotated_ = false;
    Dialog dialog_ = Dialog::none;
    std::string_view status_ = "ВЫБЕРИТЕ ПРЕДМЕТ";
};

} // namespace horizon::app
