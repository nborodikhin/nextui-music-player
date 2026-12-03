// Tests for src/ui/page/menu_page.cpp - the rows of a menu, their reload, and the views that show
// them.
//
// The layer is a test double of ui_layers.c, as in test_ui_views.cpp.

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <unistd.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "test.h"
#include "ui/page/menu_page.hpp"
#include "ui/page/page_context.hpp"
#include "ui_icons.h"
#include "ui/view/ui_compositor.hpp"
#include "ui_fonts.h"
#include "ui_layers.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
#include "config.h"
}

extern "C" void UiLayer_clear(UiLayer) {}
extern "C" void UiLayer_blit(SDL_Surface*, int, int, UiLayer) {}

namespace {

/** A menu whose ids and labels a test changes */
class TestMenuAdapter final : public MenuAdapter {
public:
    std::vector<long> ids;
    std::map<long, std::string> labels;
    std::map<long, std::string> secondaryTexts;

protected:
    std::vector<long> loadRowIds() const override { return ids; }
    MenuRow loadRow(long id) const override {
        MenuRow row;
        row.id    = id;
        row.label = labels.count(id) ? labels.at(id) : "row";
        if (secondaryTexts.count(id)) row.secondaryText = secondaryTexts.at(id);
        return row;
    }
};

class TestMenuListener final : public MenuAdapterListener {
public:
    void onRowsChanged() override { rowsChanged++; }
    void onRowChanged(int index) override { changedRows.push_back(index); }

    int rowsChanged = 0;
    std::vector<int> changedRows;
};

struct MenuFixture {
    TestMenuAdapter adapter;
    TestMenuListener listener;

    MenuFixture() {
        adapter.ids = {1, 2, 3};
        adapter.reload();
        adapter.setListener(&listener);
        // The list asks for each view that it shows
        for (int index = 0; index < adapter.getCount(); index++) adapter.getView(index);
    }
};

constexpr int kScreenW = 640;

struct DrawFixture {
    SDL_Surface* screen = SDL_CreateRGBSurfaceWithFormat(0, kScreenW, SCALE1(PILL_SIZE), 32, SDL_PIXELFORMAT_ARGB8888);
    UiCompositor compositor;
    std::unique_ptr<PageContext> context = PageContext::create(compositor);

    DrawFixture() { compositor.setScreen(screen); }
    ~DrawFixture() { SDL_FreeSurface(screen); }

    void frame(UiView& view) {
        compositor.beginLayout(*context).layoutChild(view, SDL_Rect{0, 0, kScreenW, SCALE1(PILL_SIZE)});
        compositor.drawFrame();
    }

    /**
     * Returns the left edge of the text in the right half of the row: the first column with a
     * pixel that is not the pixel at the top of that column. A band and the background are the
     * same in each row of a column, and the text is not at the top.
     */
    int getRightTextLeft() const {
        for (int x = kScreenW / 2; x < kScreenW; x++) {
            const uint32_t top = pixelAt(x, 0);
            for (int y = 1; y < screen->h; y++) {
                if (pixelAt(x, y) != top) return x;
            }
        }
        return kScreenW;
    }

    uint32_t pixelAt(int x, int y) const {
        return reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(screen->pixels) + y * screen->pitch)[x];
    }

    // Returns true where a pixel of the right quarter of the row is not transparent
    bool rightHasPixels() const {
        for (int y = 0; y < screen->h; y++) {
            const uint32_t* line = reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(screen->pixels) + y * screen->pitch);
            for (int x = kScreenW * 3 / 4; x < kScreenW; x++) {
                if (line[x] >> 24) return true;
            }
        }
        return false;
    }
};

}  // namespace

TEST(test_reload_with_new_ids_reads_the_items_again) {
    MenuFixture f;
    f.adapter.ids = {1, 4, 2, 3};
    f.adapter.reload();
    CHECK_EQ_INT(f.listener.rowsChanged, 1);
    CHECK_EQ_INT(f.adapter.getCount(), 4);
    CHECK_EQ_INT(static_cast<int>(f.adapter.getItemId(1)), 4);
}

TEST(test_reload_of_one_row_changes_that_row_only) {
    MenuFixture f;
    f.adapter.labels[2] = "new label";
    f.adapter.reload(2);
    CHECK_EQ_INT(f.listener.rowsChanged, 0);
    CHECK_EQ_INT(static_cast<int>(f.listener.changedRows.size()), 1);
    CHECK_EQ_INT(f.listener.changedRows[0], 1);
    CHECK(f.adapter.getRow(1).label == "new label");
}

TEST(test_reload_with_the_same_texts_tells_nothing) {
    MenuFixture f;
    f.adapter.reload();
    f.adapter.reload(3);
    CHECK_EQ_INT(f.listener.rowsChanged, 0);
    CHECK(f.listener.changedRows.empty());
}

TEST(test_reload_tells_each_row_whose_text_changed) {
    MenuFixture f;
    f.adapter.labels[3] = "other";
    f.adapter.reload();
    CHECK_EQ_INT(f.listener.rowsChanged, 0);
    CHECK_EQ_INT(static_cast<int>(f.listener.changedRows.size()), 1);
    CHECK_EQ_INT(f.listener.changedRows[0], 2);
}

TEST(test_row_keeps_its_view_while_its_id_stays) {
    MenuFixture f;
    const std::shared_ptr<ListItemView> before = f.adapter.getView(1);
    f.adapter.ids = {5, 1, 2, 3};
    f.adapter.reload();
    CHECK(f.adapter.getView(2) == before);
}

TEST(test_secondary_text_shows_at_the_right_of_the_row) {
    TestMenuAdapter adapter;
    adapter.ids               = {1, 2};
    adapter.labels[1]         = "a";
    adapter.labels[2]         = "a";
    adapter.secondaryTexts[2] = "Pop";
    adapter.reload();

    DrawFixture plain;
    plain.frame(*adapter.getView(0));
    CHECK(!plain.rightHasPixels());

    DrawFixture withText;
    withText.frame(*adapter.getView(1));
    CHECK(withText.rightHasPixels());
}

/** A menu with one row that has a value */
class ValueMenuAdapter final : public MenuAdapter {
protected:
    std::vector<long> loadRowIds() const override { return {1}; }
    MenuRow loadRow(long id) const override {
        MenuRow row;
        row.id       = id;
        row.label    = "a";
        row.value    = "Off";
        row.onChange = [](HorizontalDirection) {};
        return row;
    }
};

TEST(test_value_shows_its_arrows_only_while_the_row_is_selected) {
    ValueMenuAdapter adapter;
    adapter.reload();
    std::shared_ptr<ListItemView> row = adapter.getView(0);

    DrawFixture plain;
    plain.frame(*row);
    const int plainLeft = plain.getRightTextLeft();

    row->setSelected(true);
    DrawFixture selected;
    selected.frame(*row);
    // "< Off >" starts left of "Off", and both end at the right padding
    CHECK(selected.getRightTextLeft() < plainLeft);

    row->setSelected(false);
    DrawFixture again;
    again.frame(*row);
    CHECK_EQ_INT(again.getRightTextLeft(), plainLeft);
}

/** A menu whose rows have an icon or none */
class IconMenuAdapter final : public MenuAdapter {
public:
    IconId icon = ICON_NONE;

protected:
    std::vector<long> loadRowIds() const override { return {1}; }
    MenuRow loadRow(long id) const override {
        MenuRow row;
        row.id    = id;
        row.label = "a";
        row.icon  = icon;
        return row;
    }
};

TEST(test_new_icon_of_a_row_tells_the_change_of_the_row) {
    IconMenuAdapter adapter;
    TestMenuListener listener;
    adapter.reload();
    adapter.setListener(&listener);
    adapter.getView(0);
    adapter.icon = ICON_FOLDER;
    adapter.reload();
    CHECK(listener.changedRows == (std::vector<int>{0}));
    adapter.reload();
    CHECK_EQ_SZ(listener.changedRows.size(), 1u);
}

TEST(test_removed_icon_of_a_row_tells_the_change_of_the_row) {
    IconMenuAdapter adapter;
    adapter.icon = ICON_FOLDER;
    TestMenuListener listener;
    adapter.reload();
    adapter.setListener(&listener);
    adapter.getView(0);
    adapter.icon = ICON_NONE;
    adapter.reload();
    CHECK(listener.changedRows == (std::vector<int>{0}));
}

/** A menu whose row has its own A text or none */
class SelectTextMenuAdapter final : public MenuAdapter {
public:
    const char* selectText = nullptr;

protected:
    std::vector<long> loadRowIds() const override { return {1}; }
    MenuRow loadRow(long id) const override {
        MenuRow row;
        row.id         = id;
        row.label      = "a";
        row.selectText = selectText;
        return row;
    }
};

TEST(test_new_select_text_of_a_row_tells_the_change_of_the_row) {
    SelectTextMenuAdapter adapter;
    TestMenuListener listener;
    adapter.reload();
    adapter.setListener(&listener);
    adapter.getView(0);
    adapter.selectText = "QUEUED";
    adapter.reload(1);
    CHECK(listener.changedRows == (std::vector<int>{0}));
    adapter.selectText = nullptr;
    adapter.reload();
    CHECK(listener.changedRows == (std::vector<int>{0, 0}));
}

TEST(test_same_select_text_of_a_row_tells_no_change) {
    SelectTextMenuAdapter adapter;
    adapter.selectText = "QUEUED";
    TestMenuListener listener;
    adapter.reload();
    adapter.setListener(&listener);
    adapter.getView(0);
    // An equal text at another address is the same text
    static const char kQueued[] = "QUEUED";
    adapter.selectText          = kQueued;
    adapter.reload();
    CHECK(listener.changedRows.empty());
}

/** A menu whose row has a duration and a badge or none */
class BadgeMenuAdapter final : public MenuAdapter {
public:
    IconId badge = ICON_NONE;

protected:
    std::vector<long> loadRowIds() const override { return {1}; }
    MenuRow loadRow(long id) const override {
        MenuRow row;
        row.id            = id;
        row.label         = "a";
        row.secondaryText = "3:00";
        row.badge         = badge;
        return row;
    }
};

TEST(test_new_badge_of_a_row_tells_the_change_of_the_row) {
    BadgeMenuAdapter adapter;
    TestMenuListener listener;
    adapter.reload();
    adapter.setListener(&listener);
    adapter.getView(0);
    adapter.badge = ICON_DOWNLOAD;
    adapter.reload();
    CHECK(listener.changedRows == (std::vector<int>{0}));
    adapter.reload();
    CHECK_EQ_SZ(listener.changedRows.size(), 1u);
    adapter.badge = ICON_NONE;
    adapter.reload();
    CHECK(listener.changedRows == (std::vector<int>{0, 0}));
}

TEST(test_badge_shows_before_the_secondary_text) {
    if (!Icons_isLoaded()) {
        printf("    SKIP no icons at %s\n", RES_PATH);
        return;
    }
    BadgeMenuAdapter plainAdapter;
    plainAdapter.reload();
    BadgeMenuAdapter badgeAdapter;
    badgeAdapter.badge = ICON_DOWNLOAD;
    badgeAdapter.reload();
    DrawFixture plain;
    plain.frame(*plainAdapter.getView(0));
    DrawFixture withBadge;
    withBadge.frame(*badgeAdapter.getView(0));
    CHECK(withBadge.getRightTextLeft() < plain.getRightTextLeft());
    // The badge loses its place again
    badgeAdapter.badge = ICON_NONE;
    badgeAdapter.reload();
    DrawFixture removed;
    removed.frame(*badgeAdapter.getView(0));
    CHECK_EQ_INT(removed.getRightTextLeft(), plain.getRightTextLeft());
}

TEST(test_row_that_loses_its_icon_shows_the_label_at_the_left_edge) {
    if (!Icons_isLoaded()) {
        printf("    SKIP no icons at %s\n", RES_PATH);
        return;
    }
    IconMenuAdapter plainAdapter;
    plainAdapter.reload();
    IconMenuAdapter adapter;
    adapter.icon = ICON_FOLDER;
    adapter.reload();
    const std::shared_ptr<ListItemView> row = adapter.getView(0);
    DrawFixture withIcon;
    withIcon.frame(*row);
    adapter.icon = ICON_NONE;
    adapter.reload();
    // The reload shows the row in the view that the list keeps
    CHECK(adapter.getView(0) == row);
    DrawFixture plain;
    plain.frame(*plainAdapter.getView(0));
    DrawFixture removed;
    removed.frame(*row);
    for (int y = 0; y < plain.screen->h; y++) {
        for (int x = 0; x < kScreenW; x++) {
            if (plain.pixelAt(x, y) != removed.pixelAt(x, y)) {
                CHECK(false);
                return;
            }
        }
    }
}

TEST(test_row_with_an_icon_shows_it_before_the_label) {
    if (!Icons_isLoaded()) {
        printf("    SKIP no icons at %s\n", RES_PATH);
        return;
    }
    IconMenuAdapter plainAdapter;
    plainAdapter.reload();
    IconMenuAdapter iconAdapter;
    iconAdapter.icon = ICON_FOLDER;
    iconAdapter.reload();
    DrawFixture plain;
    plain.frame(*plainAdapter.getView(0));
    DrawFixture withIcon;
    withIcon.frame(*iconAdapter.getView(0));
    // The label moves right of the icon
    bool differs = false;
    for (int y = 0; y < plain.screen->h && !differs; y++) {
        for (int x = 0; x < kScreenW / 4 && !differs; x++) differs = plain.pixelAt(x, y) != withIcon.pixelAt(x, y);
    }
    CHECK(differs);
}

int main() {
    SDL_Init(0);
    if (TTF_Init() != 0) {
        printf("SKIP no TTF: %s\n", TTF_GetError());
        return 0;
    }
    // The rows of a menu pick the fonts of the app
    CFG_setFontFile(nullptr);
    Fonts_load();
    if (!Fonts_getLarge()) {
        printf("SKIP no font of the app at %s\n", RES_PATH);
        return 0;
    }
    // The text of a row takes a color of the theme
    SDL_Surface* themeScreen = SDL_CreateRGBSurfaceWithFormat(0, 1, 1, 32, SDL_PIXELFORMAT_ARGB8888);
    Theme_init(themeScreen);
    // The icons load from res/ of the checkout, as the app loads them from its pak
    if (chdir("..") == 0) {
        Icons_init();
        if (chdir("test") != 0) return 1;
    }
    RUN(test_reload_with_new_ids_reads_the_items_again);
    RUN(test_reload_of_one_row_changes_that_row_only);
    RUN(test_reload_with_the_same_texts_tells_nothing);
    RUN(test_reload_tells_each_row_whose_text_changed);
    RUN(test_row_keeps_its_view_while_its_id_stays);
    RUN(test_secondary_text_shows_at_the_right_of_the_row);
    RUN(test_value_shows_its_arrows_only_while_the_row_is_selected);
    RUN(test_new_icon_of_a_row_tells_the_change_of_the_row);
    RUN(test_removed_icon_of_a_row_tells_the_change_of_the_row);
    RUN(test_new_select_text_of_a_row_tells_the_change_of_the_row);
    RUN(test_same_select_text_of_a_row_tells_no_change);
    RUN(test_new_badge_of_a_row_tells_the_change_of_the_row);
    RUN(test_badge_shows_before_the_secondary_text);
    RUN(test_row_that_loses_its_icon_shows_the_label_at_the_left_edge);
    RUN(test_row_with_an_icon_shows_it_before_the_label);
    Icons_quit();
    SDL_FreeSurface(themeScreen);
    Fonts_unload();
    TTF_Quit();
    SDL_Quit();
    return test_summary();
}
