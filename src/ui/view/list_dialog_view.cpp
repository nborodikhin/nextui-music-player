#include "ui/view/list_dialog_view.hpp"

#include "ui_fonts.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

ListDialogView::ListDialogView(int width)
    : dialog(width, DialogView::Alignment::Center, Fonts_getMedium(), Fonts_getSmall()) {
    dialog.setScrollingContent(&rows, rows.listView);
}

void ListDialogView::layout(UiLayoutContext& context) {
    context.layoutChild(dialog, context.getMaxRect());
}

void ListDialogView::RowsView::layout(UiLayoutContext& context) {
    const UiSize space        = context.getMaxSize();
    const SDL_Rect room       = {0, 0, space.w, space.h};
    UiLayoutContext measuring = context.createMeasuringContext();
    const int count           = listView.getItemCount();
    // The height of the whole rows that fit, from the first
    int height = 0;
    for (int index = 0; index < count; index++) {
        const int rowHeight = measuring.layoutChild(listView.getItemView(index), room).getSize().h;
        if (height + rowHeight > space.h) break;
        height += rowHeight;
    }
    context.layoutChild(listView, SDL_Rect{0, 0, space.w, height});
    context.setSize(UiSize{space.w, height});
}
