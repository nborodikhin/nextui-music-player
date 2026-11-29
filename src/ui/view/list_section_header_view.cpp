#include "ui/view/list_section_header_view.hpp"

#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

namespace {

constexpr int kHeaderHeightPx = 16;
constexpr int kBottomGapPx    = 4;

}  // namespace

ListSectionHeaderView::ListSectionHeaderView(TTF_Font* font, int topGap) : label(font, true), topGap(topGap) {
    label.setColor(Theme_getColor(THEME_ROLE_SECONDARY, false));
}

bool ListSectionHeaderView::setText(const std::string& text) {
    return label.setText(text);
}

void ListSectionHeaderView::setSelected(bool) {}

void ListSectionHeaderView::layout(UiLayoutContext& context) {
    const int width  = context.getMaxSize().w;
    const int height = topGap + SCALE1(kHeaderHeightPx + kBottomGapPx);
    const int pad    = SCALE1(BUTTON_PADDING);
    context.setSize(UiSize{width, height});
    context.layoutChild(label, SDL_Rect{pad, topGap, width - pad * 2, SCALE1(kHeaderHeightPx)});
}
