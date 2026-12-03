#ifndef __UI_VIEW_LIST_DIALOG_VIEW_HPP__
#define __UI_VIEW_LIST_DIALOG_VIEW_HPP__

#include <string>

#include "ui/view/dialog_view.hpp"
#include "ui/view/list_adapter.hpp"
#include "ui/view/list_view.hpp"
#include "ui/view/ui_view.hpp"

/**
 * A dialog with a list: a title, the rows of an adapter, and a hint line, in the middle of the
 * space that the parent gives. It shows as many whole rows as the space holds, and is no higher
 * than its rows need. A scrollbar shows at the right of the rows while more rows exist than fit.
 * The page gives the list its adapter and keeps the adapter.
 */
class ListDialogView : public UiLayout {
public:
    /** Pass the width of the surface in `width`, in pixels. */
    explicit ListDialogView(int width);

    void setTitle(const std::string& text) { dialog.setTitle(text); }
    void setHint(const std::string& text) { dialog.setHint(text); }

    /** Shows the items of `adapter`, which the caller keeps alive. */
    void setAdapter(ListAdapter& adapter) { rows.listView.setAdapter(adapter); }

    void layout(UiLayoutContext& context) override;

private:
    // The page reaches the list through the controller, which keeps the selection that it shows
    friend class ListPageController;

    /** The whole rows that fit in the room that the dialog gives. */
    class RowsView : public UiLayout {
    public:
        void layout(UiLayoutContext& context) override;

        ListView listView;
    };

    RowsView rows;
    DialogView dialog;
};

#endif
