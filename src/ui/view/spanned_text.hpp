#ifndef __UI_VIEW_SPANNED_TEXT_HPP__
#define __UI_VIEW_SPANNED_TEXT_HPP__

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ui_theme.h"

/**
 * The visual style of a text span. An attribute at its default value takes the style of its
 * parent or of the view.
 */
struct SpanStyle {
    std::optional<ThemeRole> role;
    /** Font size offset from the font of the view, in steps on the UI font scale. */
    int size = 0;

    bool operator==(const SpanStyle&) const = default;
};

/** A part of a text with its visual style. */
struct TextSpan {
    std::string text;
    SpanStyle style;

    bool operator==(const TextSpan&) const = default;
};

/**
 * A text made of spans, in their order. A line break in a span starts a new line. A span starts
 * and ends between words: a line can break between two spans.
 */
class SpannedText {
public:
    /**
     * Adds `text` with `style` at the end.
     * Returns: this text, for the next call
     */
    SpannedText& add(std::string text, SpanStyle style = {}) {
        spans.push_back(TextSpan{std::move(text), style});
        return *this;
    }

    /**
     * Adds `text` and a line break with `style` at the end.
     * Returns: this text, for the next call
     */
    SpannedText& addLine(std::string text = {}, SpanStyle style = {}) {
        text += '\n';
        return add(std::move(text), style);
    }

    /**
     * Adds a line break at the end.
     * Returns: this text, for the next call
     */
    SpannedText& br() { return add("\n"); }

    const std::vector<TextSpan>& getSpans() const { return spans; }

    bool operator==(const SpannedText&) const = default;

private:
    std::vector<TextSpan> spans;
};

#endif
