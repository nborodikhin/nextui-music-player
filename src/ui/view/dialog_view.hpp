#ifndef __UI_VIEW_DIALOG_VIEW_HPP__
#define __UI_VIEW_DIALOG_VIEW_HPP__

#include <memory>
#include <span>
#include <string>

#include "input/input_events.hpp"
#include "ui/view/scroll_view.hpp"
#include "ui/view/scrollbar_view.hpp"
#include "ui/view/text_view.hpp"
#include "ui/view/ui_view.hpp"

/** The ground and the border of a dialog. */
class DialogFrameView : public UiView {
public:
    bool isDirty() const override { return dirty; }
    void draw(UiDrawContext& context) override;

private:
    bool dirty = true;
};

/**
 * A dialog in the middle of the space that the parent gives: a surface with a title, an optional
 * content view, and a hint line at the bottom. The title and the hint are in the middle of the
 * surface. It draws nothing of its own.
 */
class DialogView : public UiView {
public:
    /** The place of the content: in the middle of the surface, or at its left edge. */
    enum class Alignment : uint8_t { Center, Left };

    /** Pass the width of the surface in width, in pixels. */
    DialogView(int width, Alignment alignment, TTF_Font* titleFont, TTF_Font* hintFont);

    void setTitle(const std::string& text) { title.setText(text); }
    void setHint(const std::string& text) { hint.setText(text); }

    /**
     * Shows `content` between the title and the hint. Content that is higher than the room of the
     * dialog scrolls, and a scrollbar shows at its right. The content is narrower by the width of
     * the scrollbar, also when it fits. A centered dialog puts the content in the middle, as wide
     * as its layout makes it. The caller keeps `content` alive.
     */
    void setContent(UiView* content);

    /**
     * Shows `content` between the title and the hint, with a scrollbar that follows `scrolling`.
     * `scrolling` is `content` or a view in it, and it scrolls itself: handleButton() does not
     * move it. The content gets the height that the dialog leaves inside the margins of the
     * screen, and is narrower by the width of the scrollbar. The caller keeps both alive.
     */
    void setScrollingContent(UiView* content, const ScrollingView& scrolling);

    /** Returns the repeats of the buttons that handleButton() uses. */
    static std::span<const input::ButtonRequest> getButtonRequests();

    /**
     * Scrolls the content of setContent() for a press or a repeat of the D-pad, of the analog
     * stick or of a shoulder button: up and down by a line, left and right by a page, L1, L2 and
     * L3 back by a page, R1, R2 and R3 forward by a page.
     * Returns: true when the event is a button that scrolls
     */
    bool handleButton(const input::ButtonEvent& event);

    void layout(UiLayoutContext& context) override;

private:
    /** Lays out `text` in the middle of the surface, in the row at `y`. */
    void layoutText(UiLayoutContext& context, UiLayoutContext& measuring, TextView& text, const SDL_Rect& surface,
                    int y);

    /** Makes the scrollbar follow `target`, where it does not follow it already. */
    void setScrollbarTarget(const ScrollingView& target);

    int width;
    Alignment alignment;
    DialogFrameView frame;
    TextView title;
    TextView hint;
    UiView* content = nullptr;
    /** Scrolls the content of setContent() */
    ScrollView scrollView;
    const ScrollingView* scrolling = nullptr;
    std::unique_ptr<ScrollbarView> scrollbar;
};

#endif
