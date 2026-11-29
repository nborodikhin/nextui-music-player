#ifndef __UI_VIEW_LIST_ADAPTER_HPP__
#define __UI_VIEW_LIST_ADAPTER_HPP__

#include <memory>

#include "ui/view/list_item_view.hpp"

/** Gives a list its items. */
class ListAdapter {
public:
    virtual int getCount() const = 0;

    /** Returns the stable id of the row. */
    virtual long getItemId(int index) const = 0;

    /** Returns true when the cursor can stop on the item at `index`. */
    virtual bool isSelectable([[maybe_unused]] int index) const { return true; }

    /** Returns the view type of the item at `index`. Items with different types do not reuse views. */
    virtual int getItemType([[maybe_unused]] int index) const { return 0; }

    /** Returns the view of the item. The adapter can make it, or return a view that it keeps. */
    virtual std::shared_ptr<ListItemView> getView(int index) = 0;

protected:
    ~ListAdapter() = default;
};

#endif
