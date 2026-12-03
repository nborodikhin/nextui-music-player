#ifndef __UI_VIEW_SCROLLBAR_VIEW_HPP__
#define __UI_VIEW_SCROLLBAR_VIEW_HPP__

#include "ui/view/scrolling_view.hpp"
#include "ui/view/ui_view.hpp"

/**
 * A thin vertical track beside a scrolling view. The thumb shows the size and the place of the
 * part of the content that shows. The scrollbar hides when all of the content shows.
 */
class ScrollbarView : public UiView {
public:
    /** Follows `target`, which the caller keeps alive and lays out before this view. */
    explicit ScrollbarView(const ScrollingView& target) : target(target) {}

    /** Returns the width that the scrollbar takes beside its target, gap included, in pixels. */
    static int getWidth();

    void layout(UiLayoutContext& context) override;
    bool isDirty() const override { return dirty; }
    void draw(UiDrawContext& context) override;

private:
    const ScrollingView& target;
    /** The thumb in the coordinates of the view, after the last layout */
    SDL_Rect thumb = {0, 0, 0, 0};
    bool dirty     = true;
};

#endif
