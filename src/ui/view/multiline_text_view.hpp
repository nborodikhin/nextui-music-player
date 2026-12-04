#ifndef __UI_VIEW_MULTILINE_TEXT_VIEW_HPP__
#define __UI_VIEW_MULTILINE_TEXT_VIEW_HPP__

#include <string>
#include <vector>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "ui/view/spanned_text.hpp"
#include "ui/view/ui_view.hpp"

/**
 * A text on one or more lines, as wide as the space that the parent gives. A line breaks at a
 * space, and a word that is wider than a line breaks at a character. A line break in the text
 * starts a new line. The view is as high as the lines that it shows.
 */
class MultilineTextView : public UiView {
public:
    /** Where a line can break */
    enum class Wrap {
        Words,       // at a space, and inside a word only when the word is wider than a line
        Characters,  // after any character, thus each line is as full as the width allows
    };

    explicit MultilineTextView(TTF_Font* font);

    /** Returns: true when the wrap changed */
    bool setWrap(Wrap newWrap);
    ~MultilineTextView() override;

    /** Shows text in the primary role. Returns: true when the text changed */
    bool setText(const std::string& text);
    /** Returns: true when the text changed */
    bool setText(const SpannedText& text);

    /** Pass the height of a line in pixels, or 0 for the line spacing of the font. */
    void setLineHeight(int height);

    /** Returns the height of a line in pixels. */
    int getLineHeight() const;

    /** Pass true in `centered` to put each line in the middle of the width. The default is the left edge. */
    void setCentered(bool centered);

    /** Shows the first `count` lines only. Pass 0 to show each line. */
    void setMaxLines(int count);

    /**
     * Pass true in `cutToSpace` to show only the lines that fit in the height that the parent
     * gives. The default is each line, also below that height.
     */
    void setCutToSpace(bool cutToSpace);

    void layout(UiLayoutContext& context) override;
    bool isDirty() const override { return dirty; }
    void draw(UiDrawContext& context) override;

protected:
    void onAttach(UiContext& context) override;

private:
    /** A part of one line in one role and one font, rendered in white */
    struct Run {
        SDL_Surface* bitmap;
        TTF_Font* font;
        ThemeRole role;
        int x;
        int line;
    };

    /** Geometry of one wrapped line, in pixels */
    struct LineMetrics {
        int width   = 0;
        int height  = 0;
        int ascent  = 0;
        int descent = 0;
    };

    int getLineBoxHeight(const LineMetrics& line) const;
    void wrap(int width);
    void freeRuns();

    TTF_Font* font;
    Wrap wrapMode = Wrap::Words;
    SpannedText text;
    std::vector<Run> runs;
    std::vector<LineMetrics> lines;
    int shownLineCount  = 0;
    int fixedLineHeight = 0;
    int maxLines        = 0;
    bool cutToSpace     = false;
    bool centered       = false;
    int wrappedWidth    = -1;
    bool wrapStale   = true;
    bool dirty       = true;
};

#endif
