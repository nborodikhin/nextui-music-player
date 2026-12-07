#ifndef __UI_VIEW_LIST_VIEW_HPP__
#define __UI_VIEW_LIST_VIEW_HPP__

#include <memory>
#include <vector>

#include "ui/view/list_adapter.hpp"
#include "ui/view/list_item_view.hpp"
#include "ui/view/scrolling_view.hpp"
#include "ui/view/ui_view.hpp"

/**
 * Lays out the items of an adapter in a column, and scrolls to keep the selected item
 * visible. Skips non-selectable items during navigation. Sets the selection of each item view.
 */
class ListView : public ScrollingView {
public:
    void setAdapter(ListAdapter& adapter);

    /** Reads the items again. An id and type that stay keep their view. */
    void notifyDataChanged();

    /**
     * Moves the selection one selectable item. A move past the last selectable item goes to the
     * first, and back.
     * Returns: true when the selection moved
     */
    bool moveForward();
    bool moveBackward();

    /**
     * Moves the selection to the last selectable item of the window of visible items for
     * `pageForward()`, or to the first for `pageBackward()`. When the selection is already there,
     * moves the window one page, and selects the same edge of the new window. A window at the end
     * of the list does not move.
     * Returns: true when the selection moved, and false also when the heights of the items are
     * not known, until the next layout
     */
    bool pageForward();
    bool pageBackward();

    /**
     * Selects index (or the nearest selectable item), which the next layout scrolls into view.
     * Pass true in `center` to put the item in the middle of the list, as far as the list can
     * scroll.
     */
    void setSelectedIndex(int index, bool center = false);

    int getItemCount() const { return static_cast<int>(items.size()); }

    /** The indexes are -1 for an empty list or when no item is visible/selectable. */
    int getSelectedIndex() const { return selected; }
    int getFirstVisibleIndex() const { return items.empty() ? -1 : firstVisible; }
    int getLastVisibleIndex() const { return items.empty() ? -1 : lastVisible; }

    ListItemView& getItemView(int index) { return *items[static_cast<size_t>(index)].view; }

    /** Returns the id that the adapter gave for the item at `index`. */
    long getItemId(int index) const { return items[static_cast<size_t>(index)].id; }

    bool canScrollUp() const override;
    bool canScrollDown() const override;
    int getShownBottom() const override;
    ScrollExtent getScrollExtent() const override;

    void layout(UiLayoutContext& context) override;

private:
    struct Item {
        long id;
        int type;
        bool selectable;
        std::shared_ptr<ListItemView> view;
        int height;
    };

    /** Selects index, and sets the selection of each item view. */
    void select(int index);

    int findFirstSelectable() const;
    int findLastSelectable() const;
    int findNearestSelectable(int index, int preferredDirection = 1) const;
    /**
     * Returns the last selectable item from `first` to `last` when `direction` is positive, else
     * the first one, or -1 when no item there is selectable.
     */
    int findEdgeSelectable(int first, int last, int direction) const;
    int getTop(int index) const;
    int findLastFullyVisible(int first, int listHeight) const;
    int findFirstFullyVisible(int last, int listHeight) const;
    bool movePage(int direction);

    ListAdapter* adapter = nullptr;
    std::vector<Item> items;
    // The views that left the list. They stay until the next layout, thus the entries of the
    // frame still hold them.
    std::vector<std::shared_ptr<ListItemView>> leaving;
    bool measured      = false;
    int measuredWidth  = 0;
    int measuredHeight = 0;
    /** The next layout puts the selected item in the middle of the list */
    bool centerPending  = false;
    bool clippedMode    = false;
    bool keepPageWindow = false;
    int selected       = -1;
    int firstVisible   = 0;
    int lastVisible    = 0;
    int height         = 0;
    int scrollY        = 0;
    int totalHeight    = 0;
};

#endif
