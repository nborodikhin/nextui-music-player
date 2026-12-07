#include "ui/view/scroll_view.hpp"

#include <algorithm>
#include <array>
#include <optional>

#include "ui_fonts.h"

using namespace input;

namespace {

/** The height that the content gets to measure itself, more than any content needs */
constexpr int kMeasureHeight = 1 << 20;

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

}  // namespace

void ScrollView::setContent(UiView* newContent) {
    content = newContent;
    offset  = 0;
}

void ScrollView::scrollBy(int pixels) {
    offset = std::clamp(offset + pixels, 0, getMaxOffset());
}

void ScrollView::scrollPage(int pages) {
    scrollBy(pages * viewportHeight);
}

std::span<const ButtonRequest> ScrollView::getButtonRequests() {
    return kRequests;
}

bool ScrollView::handleButton(const ButtonEvent& event) {
    const int line                     = lineHeight > 0 ? lineHeight : Fonts_getMetric(Fonts_getLarge(), FONT_METRIC_LINE_HEIGHT);
    const std::optional<Button> button = event.getSingleButton();
    const int pagingStep               = button ? getPagingStep(*button) : 0;
    if (event.isSingleButton(Button::DpadUp) || event.isSingleButton(Button::AnalogUp)) {
        scrollBy(-line);
    } else if (event.isSingleButton(Button::DpadDown) || event.isSingleButton(Button::AnalogDown)) {
        scrollBy(line);
    } else if (pagingStep != 0) {
        scrollPage(pagingStep);
    } else {
        return false;
    }
    return true;
}

ScrollExtent ScrollView::getScrollExtent() const {
    return ScrollExtent{
        .contentHeight = contentHeight,
        .offset        = offset,
        .shownHeight   = viewportHeight,
    };
}

int ScrollView::getMaxOffset() const {
    return std::max(0, contentHeight - viewportHeight);
}

void ScrollView::layout(UiLayoutContext& context) {
    const UiSize size = context.getMaxSize();
    viewportHeight    = size.h;
    if (!content) {
        context.setSize(size);
        contentHeight = 0;
        offset        = 0;
        return;
    }

    UiLayoutContext measuring = context.createMeasuringContext();
    contentHeight = measuring.layoutChild(*content, SDL_Rect{0, 0, size.w, kMeasureHeight}).getSize().h;
    if (lineHeight > 0 && contentHeight > size.h && size.h >= lineHeight) {
        viewportHeight = size.h / lineHeight * lineHeight;
    }
    context.setSize(UiSize{size.w, viewportHeight});
    offset = std::clamp(offset, 0, getMaxOffset());
    context.layoutChild(*content, SDL_Rect{0, -offset, size.w, contentHeight});
}
