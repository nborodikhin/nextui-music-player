#include "ui/view/scrollbar_view.hpp"

#include <algorithm>

#include "ui_fonts.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

namespace {

int getTrackWidth() { return SCALE1(3); }

int getGap() { return SCALE1(4); }

void fill(SDL_Surface* surface, const SDL_Rect& rect, SDL_Color color) {
    SDL_FillRect(surface, &rect, SDL_MapRGBA(surface->format, color.r, color.g, color.b, 255));
}

}  // namespace

int ScrollbarView::getWidth() {
    return getGap() + getTrackWidth();
}

void ScrollbarView::layout(UiLayoutContext& context) {
    const UiSize size         = context.getMaxSize();
    const ScrollExtent extent = target.getScrollExtent();
    const bool overflows      = extent.contentHeight > extent.shownHeight;
    context.setSize(size);

    SDL_Rect newThumb = {0, 0, 0, 0};
    if (overflows) {
        // The thumb is no shorter than a line of the text of a dialog, thus it stays easy to see
        const int minLength = Fonts_getMetric(Fonts_getSmall(), FONT_METRIC_LINE_HEIGHT);
        const int length    = std::min(
            size.h,
            std::max(minLength, static_cast<int>(static_cast<long long>(size.h) * extent.shownHeight /
                                                  extent.contentHeight)));
        const int maxOffset = extent.contentHeight - extent.shownHeight;
        const int offset    = std::clamp(extent.offset, 0, maxOffset);
        const int top = static_cast<int>(static_cast<long long>(size.h - length) * offset / maxOffset);
        newThumb      = SDL_Rect{size.w - getTrackWidth(), top, getTrackWidth(), length};
    }
    if (overflows != isVisible() || newThumb.x != thumb.x || newThumb.y != thumb.y || newThumb.h != thumb.h) {
        dirty = true;
    }
    thumb = newThumb;
    // The compositor reads the visibility after the layout
    setVisible(overflows);
}

void ScrollbarView::draw(UiDrawContext& context) {
    dirty                = false;
    SDL_Surface* surface = context.getSurface();
    if (!surface) return;
    fill(surface, SDL_Rect{surface->w - getTrackWidth(), 0, getTrackWidth(), surface->h},
         Theme_getColor(THEME_ROLE_PROGRESS_TRACK, false));
    fill(surface, thumb, Theme_getColor(THEME_ROLE_SECONDARY, false));
}
