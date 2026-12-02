#include "ui/view/list_dialog_view.hpp"

#include "ui_fonts.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

ListDialogView::ListDialogView(int width)
    : dialog(width, DialogView::Alignment::Center, Fonts_getMedium(), Fonts_getSmall()) {
    dialog.setContent(&rows);
}

void ListDialogView::layout(UiLayoutContext& context) {
    const SDL_Rect wholeScreen    = context.getMaxRect();
    UiLayoutContext upMeasuring   = context.createMeasuringContext();
    UiLayoutContext downMeasuring = context.createMeasuringContext();
    const UiSize upSize           = upMeasuring.layoutChild(scrollUpView, wholeScreen).getSize();
    const UiSize downSize         = downMeasuring.layoutChild(scrollDownView, wholeScreen).getSize();
    rows.reservedBottom           = downSize.h;
    context.layoutChild(dialog, wholeScreen);

    // The up indicator sits in the gap above the first row, and the down indicator directly under
    // the last row that shows, as on a list screen
    const SDL_Rect list = rows.listRect;
    const int centerX   = list.x + list.w / 2;
    context.layoutChild(scrollUpView, SDL_Rect{centerX - upSize.w / 2, list.y - upSize.h, upSize.w, upSize.h});
    context.layoutChild(scrollDownView, SDL_Rect{centerX - downSize.w / 2, list.y + rows.listView.getShownBottom(),
                                                 downSize.w, downSize.h});
    // The compositor reads the visibility after the layout
    scrollUpView.setVisible(rows.listView.canScrollUp());
    scrollDownView.setVisible(rows.listView.canScrollDown());
}

void ListDialogView::RowsView::layout(UiLayoutContext& context) {
    const UiSize space        = context.getMaxSize();
    const SDL_Rect room       = {0, 0, space.w, space.h};
    UiLayoutContext measuring = context.createMeasuringContext();
    const int count           = listView.getItemCount();
    // The heights of the rows that fit, from the first. The vector keeps its memory between frames.
    std::vector<int>& heights = rowHeights;
    heights.clear();
    int height = 0;
    while (static_cast<int>(heights.size()) < count) {
        ListItemView& row   = listView.getItemView(static_cast<int>(heights.size()));
        const int rowHeight = measuring.layoutChild(row, room).getSize().h;
        if (height + rowHeight > space.h) break;
        heights.push_back(rowHeight);
        height += rowHeight;
    }
    // While more rows exist than fit, the last rows give their room to the down indicator
    const bool allFit = static_cast<int>(heights.size()) == count;
    while (!allFit && heights.size() > 1 && height + reservedBottom > space.h) {
        height -= heights.back();
        heights.pop_back();
    }
    const UiLayoutContext& list = context.layoutChild(listView, SDL_Rect{0, 0, space.w, height});
    listRect                    = list.getScreenRect();
    context.setSize(UiSize{space.w, allFit ? height : height + reservedBottom});
}
