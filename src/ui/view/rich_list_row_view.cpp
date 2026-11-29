#include "ui/view/rich_list_row_view.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

namespace {

void drawRoundedRect(SDL_Surface* surface, int x, int y, int w, int h, uint32_t packedColor) {
    if (w <= 0 || h <= 0) return;
    int r = h / 3;
    if (r > w / 2) r = w / 2;
    if (h - 2 * r > 0) {
        SDL_Rect body = {x, y + r, w, h - 2 * r};
        SDL_FillRect(surface, &body, packedColor);
    }
    for (int dy = 0; dy < r; dy++) {
        const int yd    = r - dy;
        const int inset = r - static_cast<int>(std::sqrt(static_cast<float>(r * r - yd * yd)));
        const int rowW  = w - 2 * inset;
        if (rowW <= 0) continue;
        SDL_Rect topRow    = {x + inset, y + dy, rowW, 1};
        SDL_Rect bottomRow = {x + inset, y + h - 1 - dy, rowW, 1};
        SDL_FillRect(surface, &topRow, packedColor);
        SDL_FillRect(surface, &bottomRow, packedColor);
    }
}

void drawFilledCircle(SDL_Surface* surface, const SDL_Rect& rect, uint32_t packedColor) {
    const int d = std::min(rect.w, rect.h);
    if (d <= 0) return;
    const float cx = static_cast<float>(d - 1) * 0.5f;
    const float r  = static_cast<float>(d) * 0.5f;
    const float r2 = r * r;
    for (int dy = 0; dy < d; dy++) {
        const float yd = static_cast<float>(dy) - cx;
        const float x2 = r2 - yd * yd;
        if (x2 < 0.0f) continue;
        const float half = std::sqrt(x2);
        const int x0     = std::max(0, static_cast<int>(std::ceil(cx - half)));
        const int x1     = std::min(d - 1, static_cast<int>(std::floor(cx + half)));
        if (x1 < x0) continue;
        SDL_Rect row = {rect.x + x0, rect.y + dy, x1 - x0 + 1, 1};
        SDL_FillRect(surface, &row, packedColor);
    }
}

}  // namespace

RichListRowView::RichListRowView(TTF_Font* titleFont, TTF_Font* subtitleFont)
    : titleFont(titleFont),
      subtitleFont(subtitleFont),
      shortTitle(titleFont, true),
      longTitle(titleFont, false),
      subtitleText(subtitleFont, true) {
    shortTitle.setColor(Theme_getColor(THEME_ROLE_PRIMARY, false));
    longTitle.setColor(Theme_getColor(THEME_ROLE_PRIMARY, false));
    subtitleText.setColor(Theme_getColor(THEME_ROLE_SECONDARY, false));
}

bool RichListRowView::setTitle(const std::string& title) {
    shortTitle.setText(title);
    return longTitle.setText(title);
}

bool RichListRowView::setSubtitle(const std::string& subtitle) {
    return subtitleText.setText(subtitle);
}

void RichListRowView::setSubtitleColor(SDL_Color color) {
    customSubtitleColor    = color;
    hasCustomSubtitleColor = true;
    subtitleText.setColor(color);
}

void RichListRowView::setSubtitleView(std::shared_ptr<UiView> view) {
    if (view == subtitleView) return;
    subtitleView = std::move(view);
    dirty        = true;
}

void RichListRowView::setThumbnail(SDL_Surface* newThumbnail) {
    if (thumbnail == newThumbnail) return;
    thumbnail = newThumbnail;
    dirty     = true;
}

void RichListRowView::setThumbnailPlaceholder(bool show) {
    if (thumbnailPlaceholder == show) return;
    thumbnailPlaceholder = show;
    dirty                = true;
}

void RichListRowView::setRightView(std::shared_ptr<UiView> view) {
    if (view == rightView) return;
    rightView = std::move(view);
    dirty     = true;
}

void RichListRowView::setSelected(bool newSelected) {
    if (selected == newSelected) return;
    selected = newSelected;
    shortTitle.setColor(Theme_getColor(THEME_ROLE_PRIMARY, selected));
    longTitle.setColor(Theme_getColor(THEME_ROLE_PRIMARY, selected));
    if (!hasCustomSubtitleColor) subtitleText.setColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
    if (!selected) {
        stopScrolling();
        resetScrolling();
    }
    dirty = true;
}

void RichListRowView::layout(UiLayoutContext& context) {
    const int rowH       = SCALE1(PILL_SIZE) * 3 / 2;
    const UiSize size    = {context.getMaxSize().w, std::min(context.getMaxSize().h, rowH)};
    const int padding    = SCALE1(BUTTON_PADDING);
    const int imgPadding = SCALE1(4);

    int imageAreaW = padding;
    if (thumbnail || thumbnailPlaceholder) {
        const int imgSize = size.h - imgPadding * 2;
        thumbRect         = {imgPadding, imgPadding, imgSize, imgSize};
        imageAreaW        = imgPadding + imgSize + padding;
    } else {
        thumbRect = {0, 0, 0, 0};
    }

    UiLayoutContext measuring = context.createMeasuringContext();
    SDL_Rect rightRect{};
    int rightSpace = 0;
    if (rightView) {
        const SDL_Rect rightAvail = {0, 0, std::max(0, size.w - imageAreaW - padding), size.h};
        const UiSize rightSize    = measuring.layoutChild(*rightView, rightAvail).getSize();
        rightRect                 = {size.w - padding - rightSize.w, (size.h - rightSize.h) / 2, rightSize.w, rightSize.h};
        rightSpace                = rightSize.w + padding * 2;
    }

    const int rightTextPad = padding + rowH / 6;
    const int textMaxW     = std::max(0, size.w - imageAreaW - rightTextPad - rightSpace);
    const int titleH       = TTF_FontHeight(titleFont);
    const int subH         = TTF_FontHeight(subtitleFont);
    const int topGap       = (size.h - (titleH + subH)) / 2;

    const SDL_Rect titleBounds = {imageAreaW, topGap, textMaxW, titleH};
    measuring.layoutChild(shortTitle, titleBounds);
    measuring.layoutChild(longTitle, titleBounds);

    const bool clipped      = shortTitle.isClipped();
    const bool showLongText = selected && clipped;
    if (showLongText && !longTitleShown && scrollRequested) longTitle.startScrolling();
    longTitleShown  = showLongText;
    TextView& shown = showLongText ? longTitle : shortTitle;

    UiView& subView        = subtitleView ? *subtitleView : static_cast<UiView&>(subtitleText);
    const SDL_Rect subRoom = {imageAreaW, topGap + titleH, textMaxW, subH};
    const UiSize subSize   = measuring.layoutChild(subView, subRoom).getSize();

    context.setSize(size);

    const int titleW     = clipped ? textMaxW : std::min(textMaxW, shortTitle.getSize().w);
    const int contentW   = std::max(titleW, std::min(textMaxW, subSize.w));
    const int newPillW   = imageAreaW + contentW + rightTextPad;
    const int newBandW   = rightView ? size.w : 0;
    if (newPillW != pillWidth || size.h != pillHeight || newBandW != bandWidth) {
        pillWidth  = newPillW;
        pillHeight = size.h;
        bandWidth  = newBandW;
        dirty      = true;
    }

    context.layoutChild(shown, titleBounds);
    context.layoutChild(subView, SDL_Rect{imageAreaW, topGap + titleH, textMaxW, subSize.h});
    if (rightView) context.layoutChild(*rightView, rightRect);
}

void RichListRowView::draw(UiDrawContext& context) {
    dirty = false;
    if (!selected && !thumbnail && !thumbnailPlaceholder) return;
    SDL_Surface* surface = context.getSurface();
    if (!selected && (thumbnail || thumbnailPlaceholder)) context.setContentRect(thumbRect);
    if (selected) {
        if (bandWidth > 0) {
            SDL_Rect band = {0, 0, bandWidth, pillHeight};
            context.setContentRect(band);
            drawRoundedRect(surface, 0, 0, bandWidth, pillHeight,
                            Theme_getPackedColor(THEME_ROLE_BAND_BACKGROUND, false));
        } else {
            context.setContentRect(SDL_Rect{0, 0, pillWidth, pillHeight});
        }
        drawRoundedRect(surface, 0, 0, pillWidth, pillHeight,
                        Theme_getPackedColor(THEME_ROLE_PAGE_BACKGROUND, true));
    }
    if (thumbRect.w > 0 && thumbRect.h > 0) {
        if (thumbnail) {
            SDL_Rect dst = thumbRect;
            SDL_BlitScaled(thumbnail, nullptr, surface, &dst);
        } else if (thumbnailPlaceholder) {
            drawFilledCircle(surface, thumbRect, Theme_getPackedColor(THEME_ROLE_PROGRESS_TRACK, selected));
        }
    }
}
