#include "ui/view/dialog_view.hpp"

#include <algorithm>
#include <array>
#include <optional>

#include "ui_fonts.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

using namespace input;

namespace {

constexpr std::array<ButtonRequest, 14> kRequests = {
    request::Repeat{Button::DpadUp},
    request::Repeat{Button::DpadDown},
    request::Repeat{Button::DpadLeft},
    request::Repeat{Button::DpadRight},
    request::Repeat{Button::AnalogUp},
    request::Repeat{Button::AnalogDown},
    request::Repeat{Button::AnalogLeft},
    request::Repeat{Button::AnalogRight},
    request::Repeat{Button::L1},
    request::Repeat{Button::L2},
    request::Repeat{Button::L3},
    request::Repeat{Button::R1},
    request::Repeat{Button::R2},
    request::Repeat{Button::R3},
};

/** Returns the height of a line of the text of a dialog, which is the move of UP and DOWN. */
int getLineHeight() { return Fonts_getMetric(Fonts_getSmall(), FONT_METRIC_LINE_HEIGHT); }

void fill(SDL_Surface* surface, const SDL_Rect& rect, SDL_Color color) {
    SDL_FillRect(surface, &rect, SDL_MapRGBA(surface->format, color.r, color.g, color.b, 255));
}

}  // namespace

void DialogFrameView::draw(UiDrawContext& context) {
    dirty                = false;
    SDL_Surface* surface = context.getSurface();
    if (!surface) return;
    const int w      = surface->w;
    const int h      = surface->h;
    const int border = SCALE1(2);
    fill(surface, SDL_Rect{0, 0, w, h}, Theme_getColor(THEME_ROLE_SURFACE_BACKGROUND, false));
    const SDL_Color edge = Theme_getColor(THEME_ROLE_PRIMARY, false);
    fill(surface, SDL_Rect{0, 0, w, border}, edge);
    fill(surface, SDL_Rect{0, h - border, w, border}, edge);
    fill(surface, SDL_Rect{0, 0, border, h}, edge);
    fill(surface, SDL_Rect{w - border, 0, border, h}, edge);
}

DialogView::DialogView(int width, Alignment alignment, TTF_Font* titleFont, TTF_Font* hintFont)
    : width(width), alignment(alignment), title(titleFont, true), hint(hintFont, true) {
    title.setColor(Theme_getColor(THEME_ROLE_PRIMARY, false));
    hint.setColor(Theme_getColor(THEME_ROLE_PRIMARY, false));
}

void DialogView::setContent(UiView* newContent) {
    content = newContent;
    scrollView.setContent(newContent);
    if (newContent) {
        setScrollbarTarget(scrollView);
    } else {
        scrolling = nullptr;
        scrollbar.reset();
    }
}

void DialogView::setScrollingContent(UiView* newContent, const ScrollingView& newScrolling) {
    content = newContent;
    scrollView.setContent(nullptr);
    setScrollbarTarget(newScrolling);
}

void DialogView::setScrollbarTarget(const ScrollingView& target) {
    if (scrolling == &target && scrollbar) return;
    scrolling = &target;
    scrollbar = std::make_unique<ScrollbarView>(target);
}

std::span<const ButtonRequest> DialogView::getButtonRequests() {
    return kRequests;
}

bool DialogView::handleButton(const ButtonEvent& event) {
    if (scrolling != &scrollView) return false;
    const std::optional<Button> button = event.getSingleButton();
    const int pagingStep               = button ? getPagingStep(*button) : 0;
    if (event.isSingleButton(Button::DpadUp) || event.isSingleButton(Button::AnalogUp)) {
        scrollView.scrollBy(-getLineHeight());
    } else if (event.isSingleButton(Button::DpadDown) || event.isSingleButton(Button::AnalogDown)) {
        scrollView.scrollBy(getLineHeight());
    } else if (pagingStep != 0) {
        scrollView.scrollPage(pagingStep);
    } else {
        return false;
    }
    return true;
}

void DialogView::layout(UiLayoutContext& context) {
    const UiSize space        = context.getMaxSize();
    const int padding         = SCALE1(15);
    const int top             = SCALE1(12);
    const int gap             = SCALE1(10);
    UiLayoutContext measuring = context.createMeasuringContext();
    const int textWidth       = width - 2 * padding;
    const int titleHeight = measuring.layoutChild(title, SDL_Rect{0, 0, textWidth, space.h}).getSize().h;
    const int hintHeight  = measuring.layoutChild(hint, SDL_Rect{0, 0, textWidth, space.h}).getSize().h;
    // The content gets the height that the dialog leaves inside the margins of the screen
    const int chrome      = top + titleHeight + gap + gap + hintHeight + gap;
    const int contentRoom = std::max(0, space.h - 2 * SCALE1(PADDING) - chrome);
    // The content keeps the width of the scrollbar free also when the scrollbar hides, thus it
    // wraps the same way in the two cases
    const int contentWidth = textWidth - ScrollbarView::getWidth();
    UiSize contentSize     = {0, 0};
    bool overflows         = false;
    if (content) {
        contentSize = measuring.layoutChild(*content, SDL_Rect{0, 0, contentWidth, contentRoom}).getSize();
        if (scrolling == &scrollView) {
            overflows = contentSize.h > contentRoom;
            // A text that scrolls shows whole lines
            const int line = getLineHeight();
            if (overflows) contentSize.h = contentRoom >= line ? contentRoom / line * line : contentRoom;
        } else {
            const ScrollExtent extent = scrolling->getScrollExtent();
            overflows                 = extent.contentHeight > extent.shownHeight;
        }
    }
    const int bodyHeight = content ? contentSize.h + gap : 0;
    const int height     = top + titleHeight + gap + bodyHeight + hintHeight + gap;

    const SDL_Rect surface = {(space.w - width) / 2, (space.h - height) / 2, width, height};
    context.layoutChild(frame, surface);
    layoutText(context, measuring, title, surface, surface.y + top);
    int y = surface.y + top + titleHeight + gap;
    if (content) {
        // While the scrollbar hides, the content is in the middle of the room of the two
        const int columnX = surface.x + padding + (overflows ? 0 : ScrollbarView::getWidth() / 2);
        const int x       = alignment == Alignment::Center ? columnX + (contentWidth - contentSize.w) / 2 : columnX;
        if (scrolling == &scrollView) {
            context.layoutChild(scrollView, SDL_Rect{x, y, contentSize.w, contentSize.h});
        } else {
            // The same width as the measure, thus a text with an ellipsis does not render again
            context.layoutChild(*content, SDL_Rect{x, y, contentWidth, contentSize.h});
        }
        // The scrollbar reads the extent of the content of this frame
        context.layoutChild(*scrollbar, SDL_Rect{surface.x + padding + contentWidth, y,
                                                 ScrollbarView::getWidth(), contentSize.h});
        y += contentSize.h + gap;
    }
    layoutText(context, measuring, hint, surface, y);
}

void DialogView::layoutText(UiLayoutContext& context, UiLayoutContext& measuring, TextView& text,
                            const SDL_Rect& surface, int y) {
    const int padding   = SCALE1(15);
    const int textWidth = surface.w - 2 * padding;
    const UiSize size   = measuring.layoutChild(text, SDL_Rect{0, 0, textWidth, surface.h}).getSize();
    // The title and the hint are in the middle in each dialog
    const int x = surface.x + (surface.w - size.w) / 2;
    // The same width as the measure, thus a text with an ellipsis does not render again
    context.layoutChild(text, SDL_Rect{x, y, textWidth, size.h});
}
