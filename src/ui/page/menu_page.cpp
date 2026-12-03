#include "ui/page/menu_page.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

#include "ui/view/icon_view.hpp"
#include "ui/view/list_row_view.hpp"
#include "ui/view/text_view.hpp"
#include "ui/view/ui_layout_context.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

/** The secondary text of a menu row, and a badge before it */
class MenuSecondaryView final : public UiView {
public:
    MenuSecondaryView() : text(Fonts_getTiny(), false) {
        const SDL_Color color = Theme_getColor(THEME_ROLE_PRIMARY, false);
        text.setColor(color);
        badge.setColor(color);
    }

    /** Returns: true when the text changed */
    bool setText(const std::string& newText) {
        shownText = newText;
        return text.setText(newText);
    }

    /** Pass ICON_NONE in `id` to show no badge. Returns: true when the badge changed */
    bool setBadge(IconId id) {
        if (id == badgeId) return false;
        badgeId = id;
        badge.setIcon(id);
        return true;
    }

    bool isEmpty() const { return badgeId == ICON_NONE && shownText.empty(); }

    void layout(UiLayoutContext& context) override {
        TTF_Font* font     = Fonts_getTiny();
        const int textH    = shownText.empty() ? 0 : TTF_FontHeight(font);
        const int textW    = shownText.empty() ? 0
                                               : context.createMeasuringContext()
                                                     .layoutChild(text, SDL_Rect{0, 0, context.getMaxSize().w, textH})
                                                     .getSize()
                                                     .w;
        const int iconSize = badgeId == ICON_NONE ? 0 : SCALE1(14);
        if (textW == 0) {
            context.setSize(UiSize{iconSize, iconSize});
            if (iconSize > 0) context.layoutChild(badge, SDL_Rect{0, 0, iconSize, iconSize});
            return;
        }
        const int gap = iconSize > 0 ? SCALE1(4) : 0;
        // The badge centers on the figures of the text beside it
        const int digitH = Fonts_getMetric(font, FONT_METRIC_DIGIT_HEIGHT);
        const int iconY  = Fonts_getMetric(font, FONT_METRIC_ASCENT) - (digitH + iconSize) / 2;
        // The space above and below the text is the same, thus the text keeps its line when a badge shows
        const int margin = iconSize > 0 ? std::max({0, -iconY, iconY + iconSize - textH}) : 0;
        context.setSize(UiSize{iconSize + gap + textW, textH + margin * 2});
        if (iconSize > 0) context.layoutChild(badge, SDL_Rect{0, margin + iconY, iconSize, iconSize});
        context.layoutChild(text, SDL_Rect{iconSize + gap, margin, textW, textH});
    }

private:
    TextView text;
    IconView badge{ICON_DOWNLOAD};
    IconId badgeId = ICON_NONE;
    std::string shownText;
};

/**
 * The row of a menu: the label, and at its right the value, or the badge and the secondary text.
 * The value of the selected row is between "<" and ">".
 */
class MenuRowView final : public ListRowView {
public:
    /** Shows `row`. Returns: true when a text, an icon or the A text changed */
    bool show(const MenuRow& row) {
        bool changed = setText(row.label);
        if (row.icon != icon) {
            setLeftIcon(row.icon);
            icon    = row.icon;
            changed = true;
        }
        changed      = secondaryView->setText(row.secondaryText) || changed;
        changed      = secondaryView->setBadge(row.badge) || changed;
        changed      = (value != row.value) || changed;
        value        = row.value;
        showValue();
        // The page shows the A text in its hints
        const bool sameSelectText = selectText == row.selectText ||
                                    (selectText && row.selectText && std::strcmp(selectText, row.selectText) == 0);
        selectText = row.selectText;
        return changed || !sameSelectText;
    }

    void setSelected(bool selected) override {
        ListRowView::setSelected(selected);
        showValue();
    }

private:
    /** Sets the text of `view`, and makes the view in `font` for the first text. Returns: true when the text changed */
    bool setRightText(std::shared_ptr<TextView>& view, const std::string& text, TTF_Font* font) {
        if (!view && text.empty()) return false;
        if (!view) {
            view = std::make_shared<TextView>(font, false);
            view->setColor(Theme_getColor(THEME_ROLE_PRIMARY, false));
        }
        return view->setText(text);
    }

    /** The value takes the place of the secondary text at the right edge */
    void showValue() {
        const std::string shown = isSelected() && !value.empty() ? "< " + value + " >" : value;
        setRightText(valueView, shown, Fonts_getLarge());
        if (!value.empty()) {
            setRightView(valueView);
        } else if (!secondaryView->isEmpty()) {
            setRightView(secondaryView);
        } else {
            setRightView(nullptr);
        }
    }

    std::string value;
    IconId icon            = ICON_NONE;
    const char* selectText = nullptr;
    std::shared_ptr<TextView> valueView;
    std::shared_ptr<MenuSecondaryView> secondaryView = std::make_shared<MenuSecondaryView>();
};

void MenuAdapter::reload() {
    std::vector<long> ids = loadRowIds();
    std::vector<MenuRow> newRows;
    newRows.reserve(ids.size());
    for (long id : ids) newRows.push_back(loadRow(id));

    bool idsChanged = ids.size() != rows.size();
    for (size_t index = 0; !idsChanged && index < ids.size(); index++) idsChanged = ids[index] != rows[index].id;
    rows = std::move(newRows);
    std::erase_if(views, [&ids](const auto& entry) { return std::find(ids.begin(), ids.end(), entry.first) == ids.end(); });

    // A view that the list does not hold yet shows its row when the list asks for it
    std::vector<int> changedRows;
    for (int index = 0; index < getCount(); index++) {
        if (showRow(index)) changedRows.push_back(index);
    }
    if (!listener) return;
    if (idsChanged) listener->onRowsChanged();
    for (int index : changedRows) listener->onRowChanged(index);
}

void MenuAdapter::reload(long id) {
    for (int index = 0; index < getCount(); index++) {
        if (rows[static_cast<size_t>(index)].id != id) continue;
        rows[static_cast<size_t>(index)] = loadRow(id);
        if (showRow(index) && listener) listener->onRowChanged(index);
        return;
    }
}

std::shared_ptr<ListItemView> MenuAdapter::getView(int index) {
    std::shared_ptr<MenuRowView>& view = views[getItemId(index)];
    if (!view) {
        view = std::make_shared<MenuRowView>();
        view->show(getRow(index));
    }
    return view;
}

bool MenuAdapter::showRow(int index) {
    const auto view = views.find(getItemId(index));
    if (view == views.end()) return false;
    return view->second->show(getRow(index));
}

void ArrayMenuAdapter::setRows(std::vector<MenuRow> newRows) {
    fixedRows = std::move(newRows);
    reload();
}

std::vector<long> ArrayMenuAdapter::loadRowIds() const {
    std::vector<long> ids;
    ids.reserve(fixedRows.size());
    for (const MenuRow& row : fixedRows) ids.push_back(row.id);
    return ids;
}

MenuRow ArrayMenuAdapter::loadRow(long id) const {
    for (const MenuRow& row : fixedRows) {
        if (row.id == id) return row;
    }
    return {};
}
