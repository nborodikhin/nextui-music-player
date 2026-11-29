#ifndef __UI_VIEW_LIST_SECTION_HEADER_VIEW_HPP__
#define __UI_VIEW_LIST_SECTION_HEADER_VIEW_HPP__

#include <string>

#include <SDL2/SDL_ttf.h>

#include "ui/view/list_item_view.hpp"
#include "ui/view/text_view.hpp"

/** A non-selectable section header row in a list. */
class ListSectionHeaderView final : public ListItemView {
public:
    explicit ListSectionHeaderView(TTF_Font* font, int topGap = 0);

    /** Returns: true when the text changed */
    bool setText(const std::string& text);
    void setSelected(bool selected) override;

    void layout(UiLayoutContext& context) override;

private:
    TextView label;
    int topGap;
};

#endif
