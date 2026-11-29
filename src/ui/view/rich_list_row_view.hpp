#ifndef __UI_VIEW_RICH_LIST_ROW_VIEW_HPP__
#define __UI_VIEW_RICH_LIST_ROW_VIEW_HPP__

#include <memory>
#include <string>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "ui/view/list_item_view.hpp"
#include "ui/view/text_view.hpp"

/**
 * A two-line row of a list: an optional left thumbnail, a primary title that scrolls when
 * selected, a secondary subtitle or custom subtitle view, and an optional right view.
 */
class RichListRowView final : public ListItemView {
public:
    RichListRowView(TTF_Font* titleFont, TTF_Font* subtitleFont);

    /** Returns: true when the title changed */
    bool setTitle(const std::string& title);
    /** Returns: true when the subtitle changed */
    bool setSubtitle(const std::string& subtitle);
    void setSubtitleColor(SDL_Color color);
    /** Shows `view` in the subtitle slot instead of plain subtitle text. Pass null to restore text. */
    void setSubtitleView(std::shared_ptr<UiView> view);
    const std::shared_ptr<UiView>& getSubtitleView() const { return subtitleView; }
    /** Shows `thumbnail` at the left edge, or removes it when null. The caller keeps ownership. */
    void setThumbnail(SDL_Surface* thumbnail);
    /** Pass true in `show` to reserve the thumbnail slot and draw a circular placeholder while `thumbnail` is null. */
    void setThumbnailPlaceholder(bool show);
    /** Shows `view` at the right edge, or removes it when null. */
    void setRightView(std::shared_ptr<UiView> view);
    const std::shared_ptr<UiView>& getRightView() const { return rightView; }

    void setSelected(bool selected) override;
    bool isSelected() const { return selected; }

    void startScrolling() override {
        scrollRequested = true;
        longTitle.startScrolling();
    }
    void stopScrolling() override {
        scrollRequested = false;
        longTitle.stopScrolling();
    }
    void resetScrolling() override { longTitle.resetScrolling(); }

    void layout(UiLayoutContext& context) override;
    bool isDirty() const override { return dirty; }
    void draw(UiDrawContext& context) override;

private:
    TTF_Font* titleFont;
    TTF_Font* subtitleFont;
    TextView shortTitle;
    TextView longTitle;
    TextView subtitleText;
    std::shared_ptr<UiView> subtitleView;
    std::shared_ptr<UiView> rightView;
    SDL_Surface* thumbnail = nullptr;
    SDL_Color customSubtitleColor{};
    bool hasCustomSubtitleColor = false;
    bool thumbnailPlaceholder   = false;
    bool selected               = false;
    bool dirty                  = true;
    bool scrollRequested        = false;
    bool longTitleShown         = false;
    int pillWidth               = 0;
    int pillHeight              = 0;
    int bandWidth               = 0;
    SDL_Rect thumbRect{};
};

#endif
