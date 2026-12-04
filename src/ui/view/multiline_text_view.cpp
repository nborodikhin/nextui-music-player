#include "ui/view/multiline_text_view.hpp"

#include <algorithm>
#include <functional>

#include "ui_fonts.h"
#include "utf8.h"

namespace {

int measure(TTF_Font* font, const std::string& text) {
    int width = 0;
    if (font && !text.empty()) TTF_SizeUTF8(font, text.c_str(), &width, nullptr);
    return width;
}

/** Puts the words of a text on lines that are not wider than a limit, and gives each run. */
class LineBuilder {
public:
    using Emit = std::function<void(const std::string& text, TTF_Font* font, ThemeRole role, int x, int line)>;

    LineBuilder(TTF_Font* baseFont, int width, bool breakAnywhere, Emit emit)
        : baseFont(baseFont), width(width), breakAnywhere(breakAnywhere), emit(std::move(emit)) {}

    void addSpan(const TextSpan& span) {
        const ThemeRole role     = span.style.role.value_or(THEME_ROLE_PRIMARY);
        TTF_Font* const spanFont = Fonts_getStepped(baseFont, span.style.size);
        if (breakAnywhere) {
            addCharacters(span.text, spanFont, role);
            return;
        }
        const std::string& text = span.text;
        size_t i                = 0;
        while (i < text.size()) {
            if (text[i] == '\n') {
                startLine(false);
                i++;
            } else if (text[i] == ' ') {
                spaces += ' ';
                i++;
            } else {
                size_t end = i;
                while (end < text.size() && text[end] != ' ' && text[end] != '\n') end++;
                addWord(text.substr(i, end - i), spanFont, role);
                i = end;
            }
        }
    }

    /** Returns the count of lines */
    int finish() {
        flushRun();
        return line + 1;
    }

private:
    /** Puts each character after the last one, and starts a line where the next one does not fit */
    void addCharacters(const std::string& text, TTF_Font* spanFont, ThemeRole role) {
        size_t i = 0;
        while (i < text.size()) {
            if (text[i] == '\n') {
                startLine(false);
                i++;
                continue;
            }
            const size_t next           = i + std::max(1, UTF8_charBytes(&text[i]));
            const std::string character = text.substr(i, next - i);
            if (lineHasText && getEndWith(character, spanFont, role) > width) startLine(true);
            append(character, spanFont, role);
            i = next;
        }
    }

    void addWord(const std::string& word, TTF_Font* spanFont, ThemeRole role) {
        // The spaces at the start of a line that a wrap made do not show
        const std::string lead = lineHasText || !lineWrapped ? spaces : std::string();
        spaces.clear();
        if (getEndWith(lead + word, spanFont, role) <= width) {
            append(lead + word, spanFont, role);
            return;
        }
        if (lineHasText) {
            startLine(true);
            if (measure(spanFont, word) <= width) {
                append(word, spanFont, role);
                return;
            }
        }
        breakWord(word, spanFont, role);
    }

    /** Puts a word that is wider than a line on lines of its own, at least one character on each */
    void breakWord(const std::string& word, TTF_Font* spanFont, ThemeRole role) {
        size_t start = 0;
        while (start < word.size()) {
            size_t end = start + std::max(1, UTF8_charBytes(&word[start]));
            while (end < word.size()) {
                const size_t next = end + std::max(1, UTF8_charBytes(&word[end]));
                if (lineEnd + measure(spanFont, word.substr(start, next - start)) > width) break;
                end = next;
            }
            append(word.substr(start, end - start), spanFont, role);
            start = end;
            if (start < word.size()) startLine(true);
        }
    }

    /** Returns the end of the line after `piece` in `pieceFont` and `role` */
    int getEndWith(const std::string& piece, TTF_Font* pieceFont, ThemeRole role) const {
        if (!run.empty() && runFont == pieceFont && runRole == role) {
            return runX + measure(pieceFont, run + piece);
        }
        return lineEnd + measure(pieceFont, piece);
    }

    void append(const std::string& piece, TTF_Font* pieceFont, ThemeRole role) {
        if (!run.empty() && (runFont != pieceFont || runRole != role)) flushRun();
        if (run.empty()) {
            runX    = lineEnd;
            runFont = pieceFont;
            runRole = role;
        }
        run += piece;
        lineEnd     = runX + measure(runFont, run);
        lineHasText = true;
    }

    void flushRun() {
        if (!run.empty()) emit(run, runFont, runRole, runX, line);
        run.clear();
    }

    /** Pass true in wrapped when the width of the line ends it, not a line break of the text */
    void startLine(bool wrapped) {
        flushRun();
        spaces.clear();
        line++;
        lineEnd     = 0;
        lineHasText = false;
        lineWrapped = wrapped;
    }

    TTF_Font* baseFont;
    int width;
    bool breakAnywhere;
    Emit emit;
    std::string spaces;
    std::string run;
    TTF_Font* runFont = nullptr;
    ThemeRole runRole = THEME_ROLE_PRIMARY;
    int runX          = 0;
    int lineEnd       = 0;
    int line          = 0;
    bool lineHasText  = false;
    bool lineWrapped  = false;
};

}  // namespace

MultilineTextView::MultilineTextView(TTF_Font* font) : font(font) {}

MultilineTextView::~MultilineTextView() { freeRuns(); }

bool MultilineTextView::setWrap(Wrap newWrap) {
    if (wrapMode == newWrap) return false;
    wrapMode  = newWrap;
    wrapStale = true;
    dirty     = true;
    return true;
}

bool MultilineTextView::setText(const std::string& newText) { return setText(SpannedText().add(newText)); }

bool MultilineTextView::setText(const SpannedText& newText) {
    if (text == newText) return false;
    text      = newText;
    wrapStale = true;
    dirty     = true;
    return true;
}

void MultilineTextView::setLineHeight(int height) {
    if (height == fixedLineHeight) return;
    fixedLineHeight = height;
    dirty           = true;
}

void MultilineTextView::setCentered(bool newCentered) {
    if (newCentered == centered) return;
    centered = newCentered;
    dirty    = true;
}

void MultilineTextView::setMaxLines(int count) {
    if (count == maxLines) return;
    maxLines = count;
    dirty    = true;
}

void MultilineTextView::setCutToSpace(bool newCutToSpace) {
    if (newCutToSpace == cutToSpace) return;
    cutToSpace = newCutToSpace;
    dirty      = true;
}

void MultilineTextView::onAttach(UiContext&) {
    wrapStale = true;
    dirty     = true;
}

int MultilineTextView::getLineHeight() const {
    if (fixedLineHeight > 0) return fixedLineHeight;
    return Fonts_getMetric(font, FONT_METRIC_LINE_HEIGHT);
}

int MultilineTextView::getLineBoxHeight(const LineMetrics& line) const {
    return fixedLineHeight > 0 ? fixedLineHeight : line.height;
}

void MultilineTextView::freeRuns() {
    for (const Run& run : runs) {
        if (run.bitmap) SDL_FreeSurface(run.bitmap);
    }
    runs.clear();
    lines.clear();
}

void MultilineTextView::wrap(int width) {
    freeRuns();
    wrapStale    = false;
    wrappedWidth = width;
    if (text.getSpans().empty()) return;

    // The text is white, thus the color mod of the draw gives it the color of its role
    //noinspection HardcodedColor
    const SDL_Color white = {255, 255, 255, 255};
    LineBuilder builder(
        font, width, wrapMode == Wrap::Characters,
        [this, white](const std::string& part, TTF_Font* runFont, ThemeRole role, int x, int line) {
            runs.push_back(Run{
                .bitmap = runFont ? TTF_RenderUTF8_Blended(runFont, part.c_str(), white) : nullptr,
                .font   = runFont,
                .role   = role,
                .x      = x,
                .line   = line,
            });
            if (static_cast<int>(lines.size()) <= line) lines.resize(static_cast<size_t>(line) + 1);
            lines[static_cast<size_t>(line)].width =
                std::max(lines[static_cast<size_t>(line)].width, x + measure(runFont, part));
        });
    for (const TextSpan& span : text.getSpans()) builder.addSpan(span);
    const int totalLines = builder.finish();

    const LineMetrics defaultMetrics = {
        .width   = 0,
        .height  = Fonts_getMetric(font, FONT_METRIC_LINE_HEIGHT),
        .ascent  = Fonts_getMetric(font, FONT_METRIC_ASCENT),
        .descent = Fonts_getMetric(font, FONT_METRIC_DESCENT),
    };
    if (static_cast<int>(lines.size()) < totalLines) lines.resize(totalLines);
    std::vector<bool> hasRun(totalLines, false);
    for (int i = 0; i < totalLines; i++) {
        lines[i].height  = defaultMetrics.height;
        lines[i].ascent  = defaultMetrics.ascent;
        lines[i].descent = defaultMetrics.descent;
    }
    for (const Run& run : runs) {
        const int runHeight  = Fonts_getMetric(run.font, FONT_METRIC_LINE_HEIGHT);
        const int runAscent  = Fonts_getMetric(run.font, FONT_METRIC_ASCENT);
        const int runDescent = Fonts_getMetric(run.font, FONT_METRIC_DESCENT);
        LineMetrics& m       = lines[run.line];
        if (!hasRun[run.line]) {
            hasRun[run.line] = true;
            m.height         = runHeight;
            m.ascent         = runAscent;
            m.descent        = runDescent;
        } else {
            m.height  = std::max(m.height, runHeight);
            m.ascent  = std::max(m.ascent, runAscent);
            m.descent = std::min(m.descent, runDescent);
        }
    }
}

void MultilineTextView::layout(UiLayoutContext& context) {
    const int width = context.getMaxSize().w;
    if (wrapStale || width != wrappedWidth) {
        wrap(width);
        dirty = true;
    }
    const int maxCount = maxLines > 0 ? std::min<int>(lines.size(), maxLines) : static_cast<int>(lines.size());
    int totalHeight    = 0;
    int shown          = 0;
    for (int i = 0; i < maxCount; i++) {
        const int h = getLineBoxHeight(lines[i]);
        if (cutToSpace && totalHeight + h > context.getMaxSize().h) break;
        totalHeight += h;
        shown++;
    }
    if (shown != shownLineCount) {
        shownLineCount = shown;
        dirty          = true;
    }
    context.setSize(UiSize{width, totalHeight});
}

void MultilineTextView::draw(UiDrawContext& context) {
    dirty               = false;
    SDL_Surface* target = context.getSurface();
    if (!target || shownLineCount <= 0) return;

    std::vector<int> lineTop(shownLineCount, 0);
    for (int i = 1; i < shownLineCount; i++) {
        lineTop[i] = lineTop[i - 1] + getLineBoxHeight(lines[i - 1]);
    }
    for (const Run& run : runs) {
        if (!run.bitmap || run.line >= shownLineCount) continue;
        const LineMetrics& m  = lines[run.line];
        const int boxHeight   = getLineBoxHeight(m);
        const int emHeight    = m.ascent - m.descent;
        const int baseline    = lineTop[run.line] + (boxHeight - emHeight) / 2 + m.ascent;
        const int runAscent   = Fonts_getMetric(run.font, FONT_METRIC_ASCENT);
        const SDL_Color color = Theme_getColor(run.role, false);
        SDL_SetSurfaceBlendMode(run.bitmap, SDL_BLENDMODE_BLEND);
        SDL_SetSurfaceColorMod(run.bitmap, color.r, color.g, color.b);
        const int indent = centered ? (target->w - m.width) / 2 : 0;
        SDL_Rect at      = {indent + run.x, baseline - runAscent, 0, 0};
        SDL_BlitSurface(run.bitmap, nullptr, target, &at);
    }
}
