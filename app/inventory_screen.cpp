#include "inventory_screen.hpp"
#include "menu_flow.hpp"
#include "ui_text.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace horizon::app {
namespace {

using ui::Rect;
using ui::Color;
enum InventoryCommand : ui::ControlId {
    compactTab=30, moveItem, rotateItem, inspectItem, openContainer, quickTransfer, closeContainer,
    splitItem, pinItem, favoriteItem, eraseItem, cancelDialog, adjustDown, adjustUp, confirmDialog, sortItems, searchItems, favorites
};
constexpr ui::ControlId keyBase = 100;
constexpr std::array<std::string_view,37> keys{
    "А","Б","В","Г","Д","Е","Ё","Ж","З","И","Й","К","Л",
    "М","Н","О","П","Р","С","Т","У","Ф","Х","Ц","Ч","Ш",
    "Щ","Ъ","Ы","Ь","Э","Ю","Я"," ","₽","№","×"
};

constexpr auto backButton = static_cast<ui::ControlId>(Command::back);
constexpr Color panel{0.018f,0.022f,0.026f,1}, cell{0.026f,0.033f,0.039f,1};
constexpr Color itemFill{0.085f,0.092f,0.10f,1}, text{0.76f,0.745f,0.701f,1};
constexpr Color weak{0.29f,0.32f,0.34f,1}, brass{0.485f,0.323f,0.162f,1};

void label(ui::Canvas& canvas,std::string_view name,Rect bounds,float pixel,Color color=text) {
    ui::drawText(canvas,name,bounds,pixel,color);
}

std::string_view reason(TransferError error) {
    switch (error) {
    case TransferError::none: return "ПРИМЕНЕНО";
    case TransferError::stale: return "ДАННЫЕ ИЗМЕНИЛИСЬ";
    case TransferError::missing: return "ЦЕЛЬ НЕДОСТУПНА";
    case TransferError::invalidQuantity: return "НЕДОПУСТИМОЕ КОЛИЧЕСТВО";
    case TransferError::category: return "НЕСОВМЕСТИМАЯ КАТЕГОРИЯ";
    case TransferError::rotation: return "ПОВОРОТ ЗАПРЕЩЁН";
    case TransferError::bounds: return "ВЫХОДИТ ЗА ГРАНИЦЫ";
    case TransferError::occupied: return "ЗАНЯТО ИЛИ КОНТЕЙНЕР НЕ ПУСТ";
    case TransferError::pinned: return "ПРЕДМЕТ ЗАКРЕПЛЁН";
    case TransferError::cycle: return "НЕЛЬЗЯ ВЛОЖИТЬ В ПОТОМКА";
    case TransferError::depth: return "ПРЕДЕЛ ВЛОЖЕННОСТИ";
    case TransferError::full: return "НЕТ ПОДХОДЯЩЕЙ ОБЛАСТИ";
    }
    return "ОПЕРАЦИЯ ОТКЛОНЕНА";
}

} // namespace

void InventoryScreen::restore(Inventory inventory) {
    cancel();
    inventory_ = std::move(inventory);
    stashView_ = stashGrid;
    stashOffset_ = 0;
    level_ = 0;
    choose(0);
}

void InventoryScreen::choose(ItemId id) {
    const auto* item = inventory_.get(id);
    selected_ = item ? id : 0;
    selectedRevision_ = inventory_.revision();
    rotated_ = item && item->position.rotated;
    ghost_.reset();
    placing_ = false;
    if (item) status_ = type(item->type)->label;
}

void InventoryScreen::action(TransferError result) {
    if (result == TransferError::none) choose(selected_);
    status_ = reason(result);
}

bool InventoryScreen::back() {
    if (dialog_ != Dialog::none) {
        dialog_ = Dialog::none; pendingSplit_.reset(); placing_ = false; return true;
    }
    if (placing_ || gesture_) {
        cancel(); return true;
    }
    if (stashView_ != stashGrid) {
        return command(closeContainer);
    }
    return false;
}

void InventoryScreen::cancel() {
    gesture_.reset();
    ghost_.reset();
    pendingSplit_.reset();
    dialog_ = Dialog::none;
    placing_ = false;
}

std::optional<Position> InventoryScreen::position(float x,float y) const {
    for (std::size_t i=0;i<viewCount_;++i) {
        const auto& view = views_[i];
        if (ui::contains(ui::intersection(view.cells,view.clip),x,y)) {
            return Position{view.grid,static_cast<int>((x-view.cells.x)/view.cell),
                static_cast<int>((y-view.cells.y)/view.cell)+view.first,rotated_};
        }
    }
    return std::nullopt;
}

void InventoryScreen::activate(Position target, bool fromDrag) {
    const auto* other = inventory_.at(target.grid,target.x,target.y);
    if (placing_ || fromDrag) {
        if (dialog_ == Dialog::split) return;
        if (pendingSplit_) {
            pendingSplit_ = target;
            dialog_ = Dialog::split;
        } else if (other && other->id != selected_ && !fromDrag) {
            const auto* source = inventory_.get(selected_);
            if (source && source->type == other->type && type(source->type)->stackLimit > 1) {
                const auto n = std::min(source->quantity,type(other->type)->stackLimit-other->quantity);
                action(inventory_.merge(selected_,other->id,n,selectedRevision_));
            } else {
                action(inventory_.move(selected_,target,selectedRevision_));
            }
        } else {
            action(inventory_.move(selected_,target,selectedRevision_));
        }
    } else {
        choose(other ? other->id : 0);
    }
}

bool InventoryScreen::pointer(ui::Event e) {
    if (e.kind == ui::EventKind::cancel) {
        cancel();
        return false;
    }
    if (dialog_ != Dialog::none) return false;
    const auto target = position(e.x,e.y);
    if (e.kind == ui::EventKind::scroll && target) {
        int* first = target->grid == stashView_ ? &stashOffset_ : target->grid == pocketGrid ? &pocketOffset_ : &equipmentOffset_;
        *first = std::clamp(*first-(e.wheel>0?2:-2),0,100);
        return true;
    }
    if (e.kind == ui::EventKind::down && target && !gesture_) {
        const auto* item = inventory_.at(target->grid,target->x,target->y);
        gesture_ = Gesture{e.pointer,target->grid,item?item->id:0,e.x,e.y,0,false};
        for (const auto& view : views_) if (view.grid == target->grid) gesture_->first = view.first;
        return true;
    }
    if (!gesture_ || gesture_->pointer != e.pointer) return false;
    if (e.kind == ui::EventKind::move) {
        if (!gesture_->moved && std::hypot(e.x-gesture_->x,e.y-gesture_->y)>8) {
            gesture_->moved = true;
            if (gesture_->item && !placing_) choose(gesture_->item);
        }
        if (gesture_->moved && (gesture_->item || placing_)) {
            ghost_ = target;
        } else if (gesture_->moved && gesture_->grid == stashView_) {
            stashOffset_ = std::clamp(gesture_->first+static_cast<int>((gesture_->y-e.y)/24),0,100);
        }
        return true;
    }
    if (e.kind == ui::EventKind::up) {
        const Gesture prior = *gesture_;
        gesture_.reset();
        ghost_.reset();
        if (target && (!prior.moved || prior.item || placing_)) activate(*target,prior.moved);
        return true;
    }
    return false;
}

bool InventoryScreen::command(ui::ControlId id) {
    if (dialog_ == Dialog::search && id >= keyBase && id-keyBase < keys.size()) {
        if (searchDraft_.size() < 90) searchDraft_ += keys[id-keyBase];
        return true;
    }
    const auto* item = inventory_.get(selected_);
    switch (id) {
    case compactTab: compactInventory_ = !compactInventory_; gesture_.reset(); break;
    case moveItem: if (item) { placing_ = true; pendingSplit_.reset(); status_ = "УКАЖИТЕ ПОЗИЦИЮ"; } break;
    case rotateItem:
        if (item && type(item->type)->rotates) {
            rotated_ = !rotated_;
            placing_ = true;
            status_ = rotated_ ? "ПОВОРОТ 90 / УКАЖИТЕ ЦЕЛЬ" : "ПОВОРОТ 0 / УКАЖИТЕ ЦЕЛЬ";
        }
        break;
    case inspectItem: if (item) dialog_ = Dialog::inspect; break;
    case quickTransfer:
        if (item) action(inventory_.quickMove(item->id,item->position.grid==stashGrid?pocketGrid:stashGrid,selectedRevision_));
        break;
    case openContainer:
        if (item && level_ < Inventory::maxDepth && inventory_.grid(firstNested+item->id)) {
            nestedScroll_[level_++] = stashOffset_;
            stashView_ = firstNested+item->id;
            stashOffset_ = 0;
            choose(0);
        }
        break;
    case closeContainer:
        if (stashView_ != stashGrid) {
            const auto* grid = inventory_.grid(stashView_);
            const auto* owner = grid ? inventory_.get(grid->owner) : nullptr;
            stashView_ = owner && owner->position.grid >= firstNested ? owner->position.grid : stashGrid;
            if (level_) stashOffset_ = nestedScroll_[--level_];
            choose(owner ? owner->id : 0);
        }
        break;
    case splitItem:
        if (item && item->quantity > 1) {
            placing_ = true;
            pendingSplit_ = item->position;
            splitCount_ = 1;
            status_ = "УКАЖИТЕ ЦЕЛЬ РАЗДЕЛЕНИЯ";
        }
        break;
    case pinItem: if (item) action(inventory_.setPinned(item->id,!item->pinned,selectedRevision_)); break;
    case favoriteItem: if (item) action(inventory_.setFavorite(item->id,!item->favorite,selectedRevision_)); break;
    case eraseItem: if (item && !item->pinned) dialog_ = Dialog::remove; break;
    case sortItems: dialog_ = Dialog::sort; break;
    case searchItems: dialog_ = Dialog::search; searchDraft_ = search_; break;
    case favorites: favoritesOnly_ = !favoritesOnly_; break;
    case cancelDialog: cancel(); break;
    case adjustDown:
        if (dialog_ == Dialog::search) {
            if (!searchDraft_.empty()) {
                auto i = searchDraft_.size()-1;
                while (i && (static_cast<unsigned char>(searchDraft_[i])&0xc0)==0x80) --i;
                searchDraft_.erase(i);
            }
        } else if (splitCount_ > 1) --splitCount_;
        break;
    case adjustUp:
        if (dialog_ == Dialog::search) searchDraft_.clear();
        else if (item && splitCount_ + 1 < item->quantity) ++splitCount_;
        break;
    case confirmDialog:
        if (dialog_ == Dialog::sort) action(inventory_.sort(stashView_,inventory_.revision()));
        if (dialog_ == Dialog::search) {
            search_ = searchDraft_;
            status_ = search_.empty() ? "ПОИСК СБРОШЕН" : "ПОИСК В СХРОНЕ";
        }
        if (item && dialog_ == Dialog::remove) action(inventory_.erase(item->id,selectedRevision_));
        if (item && pendingSplit_ && dialog_ == Dialog::split) action(inventory_.split(item->id,splitCount_,*pendingSplit_,selectedRevision_));
        cancel();
        break;
    default: return false;
    }
    return true;
}

void InventoryScreen::drawGrid(ui::Canvas& canvas, GridId id, Rect view, int& first,float pixel) {
    const auto* grid = inventory_.grid(id);
    if (!grid || view.width<grid->width || view.height<=0 || viewCount_ == views_.size()) return;
    const float step = std::min(48*pixel, view.width/static_cast<float>(grid->width));
    const auto visible = std::max(1,static_cast<int>(std::ceil(view.height/step)));
    first = std::clamp(first,0,std::max(0,grid->height-visible));
    const Rect cells{view.x,view.y,static_cast<float>(grid->width)*step,
                     static_cast<float>(grid->height-first)*step};
    views_[viewCount_++] = {id,cells,view,step,first};
    const auto rectAt = [&](int x,int y,int w,int h) {
        return Rect{view.x+step*static_cast<float>(x),view.y+step*static_cast<float>(y-first),
                    step*static_cast<float>(w)-1,step*static_cast<float>(h)-1};
    };
    for (int y=first;y<std::min(grid->height,first+visible);++y) {
        for (int x=0;x<grid->width;++x) (void)canvas.quad(rectAt(x,y,1,1),cell,view);
    }
    for (const auto& item : inventory_.items()) {
        if (item.position.grid != id) continue;
        const auto r = rectAt(item.position.x,item.position.y,inventory_.footprintWidth(item),inventory_.footprintHeight(item));
        const auto shown = ui::intersection(r,view);
        if (shown.width<=0 || shown.height<=0) continue;
        const bool dimmed = id == stashView_ && ((!search_.empty() && type(item.type)->label.find(search_) == std::string_view::npos)
                                                || (favoritesOnly_ && !item.favorite));
        (void)canvas.quad(r,dimmed ? panel : item.id==selected_ ? brass:itemFill,view);
        if (!dimmed && (item.quantity>1 || item.pinned || item.favorite)) {
            std::string marks = item.pinned ? "!" : item.favorite ? "+" : "";
            if (item.quantity>1) marks += std::to_string(item.quantity);
            label(canvas,marks,{shown.x+2,shown.y+2,shown.width-4,shown.height-2},std::max(1.0f,pixel-1));
        }
    }
    if (ghost_ && ghost_->grid == id) {
        if (const auto* item = inventory_.get(selected_)) {
            const auto* t = type(item->type);
            const auto ok = inventory_.preview(item->id,*ghost_) == TransferError::none;
            const auto r = rectAt(ghost_->x,ghost_->y,ghost_->rotated?t->height:t->width,ghost_->rotated?t->width:t->height);
            (void)canvas.quad(r,ok?Color{0.25f,0.48f,0.26f,0.60f}:Color{0.48f,0.12f,0.10f,0.60f},view);
            label(canvas,ok?"+":"X",ui::intersection(r,view),pixel);
        }
    }
}

void InventoryScreen::paint(ui::Canvas& canvas,ui::Input& input,Rect safe,float scale,float pixel) {
    viewCount_ = 0;
    const float gap = 6*scale;
    const float bar = 48*scale;
    const float title = 13*pixel;
    const float width = safe.width-4*gap;
    const float top = safe.y+bar+gap;
    const float height = safe.height-(bar*3+gap*4+title);
    if (width <= 0 || height <= title) return;
    const bool wide = safe.width >= 720*scale;
    const float left = safe.x+gap;
    const float firstWidth = width*(wide?0.24f:0.44f);
    const float center = left+firstWidth+gap;
    const float middleWidth = wide?width*0.30f:0;
    const float right = wide?center+middleWidth+gap:center;
    const float rightWidth = safe.x+safe.width-gap-right;
    const float listY = top+title;
    std::vector<ui::Button> buttons;
    const auto control = [&](ui::ControlId id, Rect r, std::string_view name,bool enabled=true) {
        buttons.push_back({id,r,safe,enabled});
        (void)canvas.quad(r,input.focused()==id&&enabled?brass:panel,safe);
        const auto clipped = ui::intersection({r.x+gap,r.y+gap,r.width-gap*2,r.height-gap},safe);
        const auto font = std::clamp(std::floor(clipped.width/80),1.0f,pixel);
        label(canvas,name,clipped,font,enabled?text:weak);
    };
    control(backButton,{left,safe.y,110*scale,bar},"НАЗАД");
    if (!wide) control(compactTab,{left+112*scale,safe.y,std::min(160*scale,width-112*scale),bar},
                       compactInventory_?"ЭКИПИРОВКА":"ИНВЕНТАРЬ");

    for (const auto p : {Rect{left,top,firstWidth,height},Rect{center,top,middleWidth,height},Rect{right,top,rightWidth,height}})
        (void)canvas.quad(p,panel,safe);
    if (wide || !compactInventory_) {
        label(canvas,"ЭКИПИРОВКА",{left+gap,top,firstWidth-gap*2,title},pixel);
        constexpr std::array kinds{ItemKind::head,ItemKind::armor,ItemKind::primary,ItemKind::secondary,ItemKind::rig,
                                   ItemKind::bag,ItemKind::secure};
        constexpr std::array names{"ГОЛОВА","БРОНЯ","ОРУЖИЕ 1","ОРУЖИЕ 2","РАЗГРУЗКА","РЮКЗАК","КОНТЕЙНЕР"};
        const float h = (height-title)/static_cast<float>(kinds.size());
        for (std::size_t i=0;i<kinds.size();++i) {
            const float y = listY+static_cast<float>(i)*h;
            const auto gridId = firstEquipment+static_cast<GridId>(kinds[i]);
            const float labelWidth = firstWidth*0.59f;
            label(canvas,names[i],{left+gap,y,labelWidth-gap,h},std::max(1.0f,pixel-1));
            int first = equipmentOffset_;
            drawGrid(canvas,gridId,{left+labelWidth,y,firstWidth-labelWidth-gap,h-1},first,1);
        }
    }
    if (wide || compactInventory_) {
        const float x = wide?center:left;
        const float w = wide?middleWidth:firstWidth;
        label(canvas,"КАРМАНЫ",{x+gap,top,w-2*gap,title},pixel);
        drawGrid(canvas,pocketGrid,{x+gap,listY,w-2*gap,height-title},pocketOffset_,pixel);
    }

    const auto* g = inventory_.grid(stashView_);
    unsigned used = 0;
    for (const auto& i : inventory_.items()) if (i.position.grid == stashView_)
        used+=static_cast<unsigned>(inventory_.footprintWidth(i)*inventory_.footprintHeight(i));
    const auto gridTitle = g ? std::string(stashView_==stashGrid?"СХРОН ":"КЕЙС ") + std::to_string(used)+"/"+std::to_string(g->width*g->height) : "СХРОН";
    label(canvas,gridTitle,{right+gap,top,rightWidth-2*gap,title},pixel);
    const float last = right + rightWidth;
    const float toolWidth = std::clamp(rightWidth/4,48*scale,80*scale);
    control(searchItems,{last-toolWidth,safe.y,toolWidth,bar},"ПОИСК");
    control(sortItems,{last-2*toolWidth,safe.y,toolWidth,bar},"СОРТ");
    control(favorites,{last-3*toolWidth,safe.y,toolWidth,bar},favoritesOnly_?"ИЗБР. +":"ИЗБР.");
    if (stashView_!=stashGrid) control(closeContainer,{last-4*toolWidth,safe.y,toolWidth,bar},"ВЫШЕ");
    drawGrid(canvas,stashView_,{right+gap,listY,rightWidth-2*gap,height-title},stashOffset_,pixel);

    const float foot = top+height+gap;
    const auto* item = inventory_.get(selected_);
    const std::array<std::pair<InventoryCommand,std::string_view>,10> actions{{
        {moveItem,"ПЕРЕМЕСТИТЬ"},{rotateItem,"ПОВЕРНУТЬ"},{inspectItem,"ОСМОТР"},{openContainer,"ОТКРЫТЬ"},
        {quickTransfer,"БЫСТРО"},{splitItem,"РАЗДЕЛИТЬ"},{pinItem,"ЗАКРЕП."},{favoriteItem,"ИЗБРАННОЕ"},
        {eraseItem,"УДАЛИТЬ"},{cancelDialog,"ОТМЕНА"},
    }};
    const unsigned columns = wide?10u:5u;
    const float button = width/static_cast<float>(columns);
    for (std::size_t j=0;j<actions.size();++j) {
        const auto id = actions[j].first;
        const bool available = id == cancelDialog ? placing_ : item &&
            (id != rotateItem || type(item->type)->rotates)
            && (id != openContainer || inventory_.grid(firstNested+item->id))
            && (id != splitItem || item->quantity>1)
            && (id != pinItem || item->position.grid==stashGrid)
            && (id != eraseItem || !item->pinned);
        control(id,{left+static_cast<float>(j%columns)*button,foot+static_cast<float>(j/columns)*bar,button-2,bar-2},
                actions[j].second,available);
    }
    label(canvas,status_,{left,foot+bar*static_cast<float>((actions.size()+columns-1)/columns),width,title},pixel);

    if (dialog_ == Dialog::none && (!search_.empty() || favoritesOnly_)) {
        const auto count = std::count_if(inventory_.items().begin(),inventory_.items().end(),[&](const Item& item) {
            return item.position.grid == stashView_ && type(item.type)->label.find(search_) != std::string_view::npos
                && (!favoritesOnly_ || item.favorite);
        });
        label(canvas,"НАЙДЕНО: "+std::to_string(count),{right+gap,top+9*pixel,rightWidth-2*gap,title},std::max(1.0f,pixel-1));
    }
    if (dialog_ == Dialog::none) {
        input.setButtons(buttons,backButton);
        return;
    }
    buttons.clear();
    (void)canvas.quad(safe,{0,0,0,0.60f},safe);
    if (dialog_ == Dialog::search) {
        const float button = width/13;
        const float keypadRow = std::min(bar,std::max(32*scale,(safe.height-title-gap*2)/4));
        const float y = safe.y+title;
        label(canvas,searchDraft_.empty()?"ПОИСК":searchDraft_,{left,safe.y,width,title},pixel);
        for (std::size_t k=0;k<keys.size();++k) {
            const Rect key{left+static_cast<float>(k%13)*button,y+static_cast<float>(k/13)*keypadRow,button-2,keypadRow-2};
            control(keyBase+static_cast<ui::ControlId>(k),key,keys[k]==" "?"ПРОБЕЛ":keys[k]);
        }
        const float column = width/4;
        const float toolsY = y+3*keypadRow;
        control(cancelDialog,{left,toolsY,column,bar},"НАЗАД");
        control(adjustDown,{left+column,toolsY,column,bar},"СТЕРЕТЬ");
        control(adjustUp,{left+2*column,toolsY,column,bar},"СБРОС");
        control(confirmDialog,{left+3*column,toolsY,column,bar},"НАЙТИ");
        input.setButtons(buttons,cancelDialog);
        return;
    }
    const float cardW = std::min(width,420*scale);
    const Rect card{safe.x+(safe.width-cardW)/2,safe.y+safe.height*0.22f,cardW,bar*3};
    (void)canvas.quad(card,panel,safe);
    const auto name = item ? std::string(type(item->type)->label) : "";
    const auto summary = dialog_==Dialog::sort ? "СОРТИРОВАТЬ СХРОН?" : name +
        (dialog_==Dialog::remove?" / УДАЛИТЬ?":dialog_==Dialog::split?
         " / " + std::to_string(splitCount_) : " / КОЛ-ВО " + std::to_string(item?item->quantity:0));
    label(canvas,summary,{card.x+gap,card.y+gap,card.width-gap*2,bar},pixel);
    const float bottom = card.y+2*bar;
    const float half = card.width/2;
    if (dialog_==Dialog::split) {
        control(adjustDown,{card.x,card.y+bar,half,bar},"-");
        control(adjustUp,{card.x+half,card.y+bar,half,bar},"+");
    }
    control(cancelDialog,{card.x,bottom,half,bar},"ВЕРНУТЬСЯ");
    if (dialog_!=Dialog::inspect) control(confirmDialog,{card.x+half,bottom,half,bar},"ПОДТВЕРДИТЬ");
    input.setButtons(buttons,cancelDialog);
}

} // namespace horizon::app
