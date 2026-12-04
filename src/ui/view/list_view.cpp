#include "ui/view/list_view.hpp"

#include <algorithm>
#include <cstdlib>
#include <unordered_map>
#include <utility>

namespace {

struct ViewKey {
    long id;
    int type;

    bool operator==(const ViewKey& other) const = default;
};

struct ViewKeyHash {
    size_t operator()(const ViewKey& key) const {
        return std::hash<long>{}(key.id) ^ (std::hash<int>{}(key.type) * 0x9e3779b9U);
    }
};

}  // namespace

void ListView::setAdapter(ListAdapter& newAdapter) {
    adapter = &newAdapter;
    notifyDataChanged();
}

void ListView::notifyDataChanged() {
    if (!adapter) return;
    const bool wasKeepPageWindow = keepPageWindow;
    keepPageWindow               = false;
    const bool hadSelection      = selected >= 0 && selected < getItemCount();
    const long selectedId        = hadSelection ? items[static_cast<size_t>(selected)].id : 0;
    const int selectedType       = hadSelection ? items[static_cast<size_t>(selected)].type : 0;

    struct ItemMeta {
        long id;
        int type;
        bool selectable;
    };
    std::vector<ItemMeta> oldMeta;
    oldMeta.reserve(items.size());
    std::unordered_map<ViewKey, std::shared_ptr<ListItemView>, ViewKeyHash> kept;
    for (Item& item : items) {
        oldMeta.push_back(ItemMeta{item.id, item.type, item.selectable});
        kept[ViewKey{item.id, item.type}] = std::move(item.view);
    }
    items.clear();
    const int count = adapter->getCount();
    bool sameItems  = count == static_cast<int>(oldMeta.size());
    for (int index = 0; index < count; index++) {
        const long id         = adapter->getItemId(index);
        const int type        = adapter->getItemType(index);
        const bool selectable = adapter->isSelectable(index);
        if (sameItems) {
            const ItemMeta& prev = oldMeta[static_cast<size_t>(index)];
            sameItems            = prev.id == id && prev.type == type && prev.selectable == selectable;
        }
        const auto it         = kept.find(ViewKey{id, type});
        std::shared_ptr<ListItemView> view;
        if (it != kept.end()) {
            view = std::move(it->second);
            kept.erase(it);
        } else {
            view = adapter->getView(index);
        }
        items.push_back(Item{id, type, selectable, std::move(view), 0});
    }
    for (auto& [key, view] : kept) leaving.push_back(std::move(view));

    measured     = false;
    int newIndex = -1;
    if (hadSelection) {
        for (int index = 0; index < count; index++) {
            const Item& item = items[static_cast<size_t>(index)];
            if (item.selectable && item.id == selectedId && item.type == selectedType) {
                newIndex = index;
                break;
            }
        }
    }
    if (newIndex < 0 && !items.empty()) {
        const int clamped = selected >= 0 ? std::clamp(selected, 0, count - 1) : 0;
        newIndex          = findNearestSelectable(clamped);
    }
    if (wasKeepPageWindow && sameItems && newIndex == selected) keepPageWindow = true;
    select(newIndex);
}

void ListView::select(int index) {
    selected = index;
    for (int i = 0; i < getItemCount(); i++) {
        items[static_cast<size_t>(i)].view->setSelected(i == selected);
    }
}

int ListView::findFirstSelectable() const {
    for (int i = 0; i < getItemCount(); i++) {
        if (items[static_cast<size_t>(i)].selectable) return i;
    }
    return -1;
}

int ListView::findLastSelectable() const {
    for (int i = getItemCount() - 1; i >= 0; i--) {
        if (items[static_cast<size_t>(i)].selectable) return i;
    }
    return -1;
}

int ListView::findNearestSelectable(int index, int preferredDirection) const {
    const int count = getItemCount();
    if (count <= 0) return -1;
    const int clamped = std::clamp(index, 0, count - 1);
    if (items[static_cast<size_t>(clamped)].selectable) return clamped;

    const int step = preferredDirection >= 0 ? 1 : -1;
    for (int dist = 1; dist < count; dist++) {
        const int first  = clamped + step * dist;
        const int second = clamped - step * dist;
        if (first >= 0 && first < count && items[static_cast<size_t>(first)].selectable) return first;
        if (second >= 0 && second < count && items[static_cast<size_t>(second)].selectable) return second;
    }
    return -1;
}

bool ListView::windowHasSelectable(int first, int last) const {
    for (int i = first; i <= last && i < getItemCount(); i++) {
        if (items[static_cast<size_t>(i)].selectable) return true;
    }
    return false;
}

bool ListView::moveForward() {
    if (selected < 0) return false;
    keepPageWindow  = false;
    const int count = getItemCount();
    for (int step = 1; step < count; step++) {
        const int candidate = (selected + step) % count;
        if (items[static_cast<size_t>(candidate)].selectable) {
            select(candidate);
            return true;
        }
    }
    return false;
}

bool ListView::moveBackward() {
    if (selected < 0) return false;
    keepPageWindow  = false;
    const int count = getItemCount();
    for (int step = 1; step < count; step++) {
        const int candidate = (selected + count - step) % count;
        if (items[static_cast<size_t>(candidate)].selectable) {
            select(candidate);
            return true;
        }
    }
    return false;
}

bool ListView::pageForward() { return movePage(1); }

bool ListView::pageBackward() { return movePage(-1); }

bool ListView::movePage(int direction) {
    if (!measured || selected < 0) return false;
    const int firstSel = findFirstSelectable();
    const int lastSel  = findLastSelectable();
    if (firstSel < 0 || lastSel < 0) return false;

    const int last = getItemCount() - 1;
    if (direction > 0 && lastVisible >= lastSel) {
        if (selected == lastSel) return false;
        select(lastSel);
        return true;
    }
    if (direction < 0 && firstVisible <= firstSel) {
        if (selected == firstSel) return false;
        select(firstSel);
        return true;
    }

    const int cursorTop = getTop(selected) - scrollY;
    int newFirst        = direction > 0 ? std::min(lastVisible + 1, findFirstFullyVisible(last, height))
                                        : findFirstFullyVisible(std::max(0, firstVisible - 1), height);
    int newLast         = findLastFullyVisible(newFirst, height);

    while (!windowHasSelectable(newFirst, newLast)) {
        if (direction > 0) {
            if (newLast >= last) break;
            const int nextFirst = std::min(newLast + 1, findFirstFullyVisible(last, height));
            if (nextFirst <= newFirst) break;
            newFirst = nextFirst;
        } else {
            if (newFirst <= 0) break;
            const int prevFirst = findFirstFullyVisible(newFirst - 1, height);
            if (prevFirst >= newFirst) break;
            newFirst = prevFirst;
        }
        newLast = findLastFullyVisible(newFirst, height);
    }

    if (!windowHasSelectable(newFirst, newLast)) {
        const int edge = direction > 0 ? lastSel : firstSel;
        if (selected == edge) return false;
        select(edge);
        return true;
    }

    firstVisible   = newFirst;
    lastVisible    = newLast;
    scrollY        = getTop(newFirst);
    clippedMode    = false;
    keepPageWindow = true;

    const int windowTop = scrollY;
    int target          = newFirst;
    while (target < newLast && getTop(target + 1) - windowTop <= cursorTop) target++;

    if (!items[static_cast<size_t>(target)].selectable) {
        int best     = -1;
        int bestDist = 0;
        for (int i = newFirst; i <= newLast; i++) {
            if (!items[static_cast<size_t>(i)].selectable) continue;
            const int dist = std::abs((getTop(i) - windowTop) - cursorTop);
            if (best < 0 || dist < bestDist || (dist == bestDist && direction > 0)) {
                best     = i;
                bestDist = dist;
            }
        }
        target = best;
    }
    select(target);
    return true;
}

void ListView::setSelectedIndex(int index, bool center) {
    keepPageWindow = false;
    if (items.empty()) {
        select(-1);
        centerPending = false;
        return;
    }
    select(findNearestSelectable(index));
    centerPending = center && selected >= 0;
}

int ListView::getTop(int index) const {
    int top = 0;
    for (int i = 0; i < index; i++) top += items[static_cast<size_t>(i)].height;
    return top;
}

int ListView::findLastFullyVisible(int first, int listHeight) const {
    int last   = first;
    int bottom = items[static_cast<size_t>(first)].height;
    while (last + 1 < getItemCount() && bottom + items[static_cast<size_t>(last + 1)].height <= listHeight) {
        last++;
        bottom += items[static_cast<size_t>(last)].height;
    }
    return last;
}

int ListView::findFirstFullyVisible(int last, int listHeight) const {
    int first = last;
    int top   = items[static_cast<size_t>(last)].height;
    while (first > 0 && top + items[static_cast<size_t>(first - 1)].height <= listHeight) {
        first--;
        top += items[static_cast<size_t>(first)].height;
    }
    return first;
}

bool ListView::canScrollUp() const {
    if (items.empty()) return false;
    return clippedMode ? scrollY > 0 : getFirstVisibleIndex() > 0;
}

bool ListView::canScrollDown() const {
    if (items.empty()) return false;
    if (clippedMode) return scrollY + height < totalHeight;
    const int last = getLastVisibleIndex();
    return last >= 0 && last < getItemCount() - 1;
}

int ListView::getShownBottom() const {
    if (items.empty()) return 0;
    if (clippedMode) return std::min(height, std::max(0, totalHeight - scrollY));
    int bottom = 0;
    for (int index = getFirstVisibleIndex(); index >= 0 && index <= getLastVisibleIndex(); index++) {
        bottom += items[static_cast<size_t>(index)].view->getSize().h;
    }
    return bottom;
}

ScrollExtent ListView::getScrollExtent() const {
    // The part that shows is the whole rows, thus the extent reaches the end with the last row
    return ScrollExtent{
        .contentHeight = totalHeight,
        .offset        = scrollY,
        .shownHeight   = getShownBottom(),
    };
}

void ListView::layout(UiLayoutContext& context) {
    leaving.clear();
    const UiSize size = context.getSize();
    height            = size.h;
    if (items.empty()) {
        scrollY     = 0;
        totalHeight = 0;
        clippedMode = false;
        return;
    }

    if (!measured || size.w != measuredWidth || size.h != measuredHeight) {
        UiLayoutContext measuring = context.createMeasuringContext();
        totalHeight               = 0;
        for (Item& item : items) {
            item.height = measuring.layoutChild(*item.view, SDL_Rect{0, 0, size.w, size.h}).getSize().h;
            totalHeight += item.height;
        }
        measured       = true;
        measuredWidth  = size.w;
        measuredHeight = size.h;
    }

    if (selected < 0) {
        firstVisible = 0;
        lastVisible  = findLastFullyVisible(0, size.h);
        scrollY      = 0;
        clippedMode  = totalHeight > size.h && items[0].height > size.h;
    } else {
        const int firstSel = findFirstSelectable();
        if (std::exchange(centerPending, false)) {
            const int roomAbove = (size.h - items[static_cast<size_t>(selected)].height) / 2;
            int first           = selected;
            int above           = 0;
            while (first > 0 && above + items[static_cast<size_t>(first - 1)].height <= roomAbove) {
                first--;
                above += items[static_cast<size_t>(first)].height;
            }
            firstVisible = std::min(first, findFirstFullyVisible(getItemCount() - 1, size.h));
        }
        firstVisible = std::clamp(firstVisible, 0, getItemCount() - 1);

        if (!keepPageWindow && selected == firstSel && firstSel > 0) {
            const int selectedBottom = getTop(selected) + items[static_cast<size_t>(selected)].height;
            if (selectedBottom <= size.h) {
                firstVisible = 0;
                lastVisible  = findLastFullyVisible(0, size.h);
                scrollY      = 0;
                clippedMode  = false;
            } else {
                scrollY      = selectedBottom - size.h;
                clippedMode  = true;
                lastVisible  = selected;
                firstVisible = 0;
                while (firstVisible < selected &&
                       getTop(firstVisible) + items[static_cast<size_t>(firstVisible)].height <= scrollY) {
                    firstVisible++;
                }
            }
        } else {
            if (selected < firstVisible) firstVisible = selected;
            while (selected > findLastFullyVisible(firstVisible, size.h)) firstVisible++;
            lastVisible = findLastFullyVisible(firstVisible, size.h);
            scrollY     = getTop(firstVisible);
            clippedMode = false;
        }
    }

    int top = 0;
    for (Item& item : items) {
        const int y            = top - scrollY;
        UiLayoutContext& child = context.layoutChild(*item.view, SDL_Rect{0, y, size.w, item.height});
        const bool outside     = clippedMode ? (y + item.height <= 0 || y >= size.h) : (y < 0 || y + item.height > size.h);
        if (outside) child.setVisible(false);
        top += item.height;
    }
}
