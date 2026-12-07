// Tests for src/ui/page/list_page_controller.cpp - the cursor buttons of a list screen, the call of
// Left and Right to the page, and the selection that the page knows. Also tests the list of a
// dialog, src/ui/view/list_dialog_view.cpp, which only the controller moves.
//
// The layer is a test double of ui_layers.c, as in test_ui_views.cpp.

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include <cstdint>
#include <iterator>
#include <memory>
#include <vector>

#include "test.h"
#include "ui/page/list_page_controller.hpp"
#include "ui/page/page_context.hpp"
#include "ui/view/list_dialog_view.hpp"
#include "ui/view/list_screen_view.hpp"
#include "ui/view/ui_compositor.hpp"
#include "ui_layers.h"
#include "ui_theme.h"
#include "ui_fonts.h"
#include "ui_utils.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
#include "config.h"
}

extern "C" void UiLayer_clear(UiLayer) {}
extern "C" void UiLayer_blit(SDL_Surface*, int, int, UiLayer) {}

using namespace input;

namespace {

TTF_Font* testFont = nullptr;

// An item of 10 pixels
class TestItem : public ListItemView {
public:
    void layout(UiLayoutContext& context) override { context.setSize(UiSize{context.getMaxSize().w, 10}); }
    bool isDirty() const override { return false; }
    void draw(UiDrawContext&) override {}
    // A row that loses the selection stops its text, as ListRowView does
    void setSelected(bool value) override {
        selected = value;
        if (!value) scrolling = false;
    }
    void startScrolling() override { scrolling = true; }
    void stopScrolling() override { scrolling = false; }
    void resetScrolling() override { resets++; }

    long id        = 0;
    bool selected  = false;
    bool scrolling = false;
    int resets     = 0;
};

class TestAdapter : public ListAdapter {
public:
    std::vector<long> ids;
    int getCount() const override { return static_cast<int>(ids.size()); }
    long getItemId(int index) const override { return ids[static_cast<size_t>(index)]; }
    std::shared_ptr<ListItemView> getView(int index) override {
        auto item = std::make_shared<TestItem>();
        item->id  = getItemId(index);
        return item;
    }
};

class TestListener : public ListPageListener {
public:
    bool onLeftRight(int listItemPosition, HorizontalDirection direction, bool isRepeat) override {
        leftRightCalls.push_back({listItemPosition, direction, isRepeat});
        return handleLeftRight;
    }
    void onSelectionChanged(int listItemPosition) override { selections.push_back(listItemPosition); }

    struct LeftRightCall {
        int position;
        HorizontalDirection direction;
        bool isRepeat;
    };
    bool handleLeftRight = false;
    std::vector<LeftRightCall> leftRightCalls;
    std::vector<int> selections;
};

// Six items of 10 pixels in a list of 35: three whole items show
constexpr int kListHeight = 35;
constexpr int kScreenW    = 640;

// The screen around the list: the two pill rows of the screen and their padding
int getScreenHeight() { return 2 * SCALE1(PADDING + PILL_SIZE) + kListHeight; }

struct Fixture {
    SDL_Surface* screen = SDL_CreateRGBSurfaceWithFormat(0, kScreenW, getScreenHeight(), 32, SDL_PIXELFORMAT_ARGB8888);
    UiCompositor compositor;
    std::unique_ptr<PageContext> context = PageContext::create(compositor);
    OwnerScheduler scheduler{1};
    TestAdapter adapter;
    ListScreenView view;
    TestListener listener;
    ListPageController controller{view, scheduler, listener};
    uint32_t elapsed = 0;

    explicit Fixture(std::vector<long> ids = {1, 2, 3, 4, 5, 6}) {
        compositor.setScreen(screen);
        scheduler.setContext(*context);
        adapter.ids = std::move(ids);
        view.setAdapter(adapter);
        layout();
        controller.start();
    }
    ~Fixture() { SDL_FreeSurface(screen); }

    TestItem& item(int index) { return static_cast<TestItem&>(controller.getItemView(index)); }
    int selected() const { return controller.getSelectedIndex(); }

    // Lays out the screen, thus a page move knows the heights of the items
    void layout() {
        UiLayoutContext& root = compositor.beginLayout(*context);
        root.layoutChild(view, SDL_Rect{0, 0, kScreenW, getScreenHeight()});
    }

    void tick(uint32_t stepMs) {
        elapsed += stepMs;
        context->startFrame(elapsed, context->getActiveTime() + stepMs);
        context->runFrameTasks();
    }

    bool press(Button button) { return controller.onButtonEvent(ButtonEvent{0, event::ShortPress{button}}); }
    bool repeat(Button button) { return controller.onButtonEvent(ButtonEvent{0, event::Repeat{button}}); }
};

TEST(test_up_and_down_move_one_row_and_wrap) {
    Fixture f;
    CHECK(f.press(Button::DpadDown));
    CHECK_EQ_INT(f.selected(), 1);
    CHECK(f.press(Button::AnalogUp));
    CHECK_EQ_INT(f.selected(), 0);
    CHECK(f.press(Button::DpadUp));
    CHECK_EQ_INT(f.selected(), 5);
    CHECK(f.press(Button::AnalogDown));
    CHECK_EQ_INT(f.selected(), 0);
}

TEST(test_repeat_acts_as_a_press) {
    Fixture f;
    CHECK(f.repeat(Button::DpadDown));
    CHECK(f.repeat(Button::DpadDown));
    CHECK_EQ_INT(f.selected(), 2);
}

TEST(test_left_and_right_go_to_the_page_with_the_selected_position) {
    Fixture f;
    f.press(Button::DpadDown);
    f.listener.handleLeftRight = true;
    CHECK(f.press(Button::DpadRight));
    CHECK(f.press(Button::AnalogLeft));
    CHECK_EQ_SZ(f.listener.leftRightCalls.size(), 2u);
    CHECK_EQ_INT(f.listener.leftRightCalls[0].position, 1);
    CHECK(f.listener.leftRightCalls[0].direction == HorizontalDirection::Right);
    CHECK(f.listener.leftRightCalls[1].direction == HorizontalDirection::Left);
    CHECK(!f.listener.leftRightCalls[0].isRepeat);
    // The page handled them, thus the cursor stays
    CHECK_EQ_INT(f.selected(), 1);
}

TEST(test_held_left_and_right_go_to_the_page_as_repeats) {
    Fixture f;
    f.listener.handleLeftRight = true;
    CHECK(f.repeat(Button::DpadRight));
    CHECK_EQ_SZ(f.listener.leftRightCalls.size(), 1u);
    CHECK(f.listener.leftRightCalls[0].isRepeat);
    CHECK_EQ_INT(f.selected(), 0);
}

TEST(test_left_and_right_that_the_page_does_not_handle_go_to_the_edge_and_then_page) {
    Fixture f;
    CHECK(f.press(Button::DpadRight));
    CHECK_EQ_INT(f.selected(), 2);
    CHECK(f.press(Button::DpadRight));
    CHECK_EQ_INT(f.selected(), 5);
    CHECK(f.press(Button::DpadLeft));
    CHECK_EQ_INT(f.selected(), 3);
    CHECK(f.press(Button::DpadLeft));
    CHECK_EQ_INT(f.selected(), 0);
    CHECK_EQ_SZ(f.listener.leftRightCalls.size(), 4u);
}

TEST(test_shoulder_buttons_go_to_the_edge_and_then_page) {
    Fixture f;
    CHECK(f.press(Button::R1));
    CHECK_EQ_INT(f.selected(), 2);
    CHECK(f.press(Button::R3));
    CHECK_EQ_INT(f.selected(), 5);
    CHECK(f.press(Button::L2));
    CHECK_EQ_INT(f.selected(), 3);
    CHECK(f.press(Button::L3));
    CHECK_EQ_INT(f.selected(), 0);
    CHECK(f.repeat(Button::R2));
    CHECK_EQ_INT(f.selected(), 2);
    CHECK(f.repeat(Button::L1));
    CHECK_EQ_INT(f.selected(), 0);
    CHECK_EQ_SZ(f.listener.leftRightCalls.size(), 0u);
}

// A row that takes LEFT and RIGHT, such as a setting, does not get a shoulder button
TEST(test_shoulder_buttons_page_past_a_row_that_takes_left_and_right) {
    Fixture f;
    f.listener.handleLeftRight = true;
    CHECK(f.press(Button::R1));
    CHECK_EQ_INT(f.selected(), 2);
    CHECK_EQ_SZ(f.listener.leftRightCalls.size(), 0u);
}

TEST(test_start_gives_the_first_selection) {
    Fixture f;
    CHECK_EQ_SZ(f.listener.selections.size(), 1u);
    CHECK_EQ_INT(f.listener.selections[0], 0);
    CHECK(f.item(0).selected);
}

TEST(test_move_gives_the_new_selection) {
    Fixture f;
    f.press(Button::DpadDown);
    CHECK_EQ_SZ(f.listener.selections.size(), 2u);
    CHECK_EQ_INT(f.listener.selections[1], 1);
}

TEST(test_move_starts_the_wait_before_the_new_row_scrolls) {
    Fixture f;
    f.press(Button::DpadDown);
    CHECK(!f.item(1).scrolling);
    f.tick(SCROLL_START_DELAY - 1);
    CHECK(!f.item(1).scrolling);
    f.tick(1);
    CHECK(f.item(1).scrolling);
    f.press(Button::DpadDown);
    f.tick(SCROLL_START_DELAY);
    CHECK(!f.item(1).scrolling);
    CHECK(f.item(2).scrolling);
}

TEST(test_data_change_gives_the_new_selection_when_the_selected_row_goes_away) {
    Fixture f({1, 2, 3});
    f.press(Button::DpadDown);
    f.adapter.ids = {1, 3};
    f.controller.notifyDataChanged();
    CHECK_EQ_SZ(f.listener.selections.size(), 3u);
    CHECK_EQ_INT(f.listener.selections[2], 1);
    CHECK_EQ_INT(f.controller.getItemCount(), 2);
    CHECK_EQ_SZ(f.item(1).id, 3u);
}

TEST(test_data_change_gives_the_new_position_when_a_row_comes_before_the_selection) {
    Fixture f({1, 2, 3});
    f.press(Button::DpadDown);
    f.adapter.ids = {9, 1, 2, 3};
    f.controller.notifyDataChanged();
    CHECK_EQ_SZ(f.listener.selections.size(), 3u);
    CHECK_EQ_INT(f.listener.selections[2], 2);
}

TEST(test_data_change_with_the_same_selection_gives_nothing) {
    Fixture f({1, 2, 3});
    f.adapter.ids = {1, 2, 3, 4};
    f.controller.notifyDataChanged();
    CHECK_EQ_SZ(f.listener.selections.size(), 1u);
}

TEST(test_other_buttons_are_not_handled) {
    Fixture f;
    CHECK(!f.press(Button::A));
    CHECK(!f.press(Button::B));
    CHECK(!f.press(Button::X));
    CHECK(!f.controller.onButtonEvent(ButtonEvent{0, event::LongPress{Button::DpadDown}}));
    CHECK_EQ_INT(f.selected(), 0);
    CHECK_EQ_SZ(f.listener.leftRightCalls.size(), 0u);
    CHECK_EQ_SZ(f.listener.selections.size(), 1u);
}

TEST(test_set_selection_restarts_the_row_and_gives_the_new_selection) {
    Fixture f;
    const int resets = f.item(2).resets;
    f.controller.setSelectedIndex(2);
    CHECK_EQ_INT(f.selected(), 2);
    CHECK_EQ_SZ(f.listener.selections.size(), 2u);
    CHECK_EQ_INT(f.listener.selections[1], 2);
    CHECK_EQ_INT(f.item(2).resets, resets + 1);
    f.tick(SCROLL_START_DELAY);
    CHECK(f.item(2).scrolling);
}

TEST(test_set_selection_of_the_shown_selection_gives_nothing) {
    Fixture f;
    const int resets = f.item(0).resets;
    f.controller.setSelectedIndex(0);
    CHECK_EQ_SZ(f.listener.selections.size(), 1u);
    CHECK_EQ_INT(f.item(0).resets, resets);
}

TEST(test_controller_gives_the_items_of_the_list) {
    Fixture f;
    CHECK_EQ_INT(f.controller.getItemCount(), 6);
    CHECK_EQ_SZ(f.item(4).id, 5u);
}


// The list of a dialog

constexpr int kDialogScreenH = 600;

/** A dialog list on a screen, operated by its controller */
struct DialogFixture {
    SDL_Surface* screen = SDL_CreateRGBSurfaceWithFormat(0, kScreenW, kDialogScreenH, 32, SDL_PIXELFORMAT_ARGB8888);
    UiCompositor compositor;
    std::unique_ptr<PageContext> context = PageContext::create(compositor);
    OwnerScheduler scheduler{1};
    TestAdapter adapter;
    ListDialogView view{SCALE1(260)};
    TestListener listener;
    ListPageController controller{view, scheduler, listener};

    explicit DialogFixture(int count) {
        compositor.setScreen(screen);
        scheduler.setContext(*context);
        for (long id = 1; id <= count; id++) adapter.ids.push_back(id);
        view.setAdapter(adapter);
        controller.notifyDataChanged();
        layout();
        controller.start();
    }
    ~DialogFixture() { SDL_FreeSurface(screen); }

    /** The layout of the view: the dialog */
    const UiLayoutContext* root = nullptr;

    void layout() {
        UiLayoutContext& top = compositor.beginLayout(*context);
        root                 = &top.layoutChild(view, SDL_Rect{0, 0, kScreenW, kDialogScreenH});
    }

    const UiLayoutContext& child(const UiLayoutContext& parent, size_t index) const {
        return *std::next(parent.getChildren().begin(), static_cast<long>(index));
    }
    /** The frame of the dialog: its first child */
    SDL_Rect frame() const { return child(child(*root, 0), 0).getScreenRect(); }
    /** The rows: the content of the dialog, after the frame and the title */
    SDL_Rect rows() const { return child(child(*root, 0), 2).getScreenRect(); }
    /** The scrollbar: after the rows */
    bool scrollbarShows() const { return child(child(*root, 0), 3).getView()->isVisible(); }

    bool press(Button button) { return controller.onButtonEvent(ButtonEvent{0, event::ShortPress{button}}); }
};

/** Returns the room that a dialog gives its rows on the screen of the fixture */
int getDialogRoom() {
    DialogFixture empty(0);
    return kDialogScreenH - 2 * SCALE1(PADDING) - empty.frame().h;
}

TEST(test_dialog_with_few_rows_is_as_high_as_its_rows) {
    const int room = getDialogRoom();
    DialogFixture empty(0);
    DialogFixture f(3);
    CHECK_EQ_INT(f.rows().h, 30);
    CHECK_EQ_INT(f.frame().h, empty.frame().h + 30);
    CHECK(30 < room);
    CHECK(!f.scrollbarShows());
}

TEST(test_dialog_with_more_rows_than_the_room_shows_whole_rows_and_the_scrollbar) {
    const int room = getDialogRoom();
    DialogFixture f(room / 10 + 5);
    CHECK(f.rows().h <= room);
    CHECK_EQ_INT(f.rows().h % 10, 0);
    CHECK(f.rows().h + 10 > room);
    CHECK(f.scrollbarShows());
}

// A list in a dialog, such as Add to Playlist, pages on the shoulder buttons
TEST(test_dialog_pages_its_rows_on_the_shoulder_buttons) {
    DialogFixture f(getDialogRoom() / 10 + 5);
    CHECK(f.press(Button::R3));
    CHECK(f.controller.getSelectedIndex() > 0);
    CHECK(f.press(Button::L1));
    CHECK_EQ_INT(f.controller.getSelectedIndex(), 0);
}

TEST(test_dialog_keeps_its_height_when_the_cursor_goes_to_the_last_row) {
    DialogFixture f(getDialogRoom() / 10 + 5);
    const SDL_Rect before = f.frame();
    CHECK(f.press(Button::DpadUp));
    CHECK_EQ_INT(f.controller.getSelectedIndex(), static_cast<int>(f.adapter.ids.size()) - 1);
    f.layout();
    CHECK(f.scrollbarShows());
    CHECK_EQ_INT(f.frame().h, before.h);
    CHECK_EQ_INT(f.frame().y, before.y);
}

TEST(test_dialog_start_starts_the_wait_before_the_selected_row_scrolls) {
    DialogFixture f(3);
    f.context->startFrame(SCROLL_START_DELAY, SCROLL_START_DELAY);
    f.context->runFrameTasks();
    CHECK(static_cast<TestItem&>(f.controller.getItemView(0)).scrolling);
}

}  // namespace

int main() {
    SDL_Init(0);
    if (TTF_Init() != 0) {
        printf("SKIP no TTF: %s\n", TTF_GetError());
        return 0;
    }
    testFont = TTF_OpenFont("../NextUI/workspace/all/show2/RoundedMplus1c-Bold-reduced.ttf", 18);
    if (!testFont) {
        printf("SKIP no font: %s\n", TTF_GetError());
        return 0;
    }
    // The screen views and the rows of a list pick the fonts of the app
    CFG_setFontFile(nullptr);
    Fonts_load();
    if (!Fonts_getLarge()) {
        printf("SKIP no font of the app at %s\n", RES_PATH);
        return 0;
    }
    // The title of a screen takes a color of the theme
    SDL_Surface* themeScreen = SDL_CreateRGBSurfaceWithFormat(0, 1, 1, 32, SDL_PIXELFORMAT_ARGB8888);
    Theme_init(themeScreen);
    RUN(test_up_and_down_move_one_row_and_wrap);
    RUN(test_repeat_acts_as_a_press);
    RUN(test_left_and_right_go_to_the_page_with_the_selected_position);
    RUN(test_held_left_and_right_go_to_the_page_as_repeats);
    RUN(test_left_and_right_that_the_page_does_not_handle_go_to_the_edge_and_then_page);
    RUN(test_shoulder_buttons_go_to_the_edge_and_then_page);
    RUN(test_shoulder_buttons_page_past_a_row_that_takes_left_and_right);
    RUN(test_start_gives_the_first_selection);
    RUN(test_move_gives_the_new_selection);
    RUN(test_move_starts_the_wait_before_the_new_row_scrolls);
    RUN(test_data_change_gives_the_new_selection_when_the_selected_row_goes_away);
    RUN(test_data_change_gives_the_new_position_when_a_row_comes_before_the_selection);
    RUN(test_data_change_with_the_same_selection_gives_nothing);
    RUN(test_other_buttons_are_not_handled);
    RUN(test_set_selection_restarts_the_row_and_gives_the_new_selection);
    RUN(test_set_selection_of_the_shown_selection_gives_nothing);
    RUN(test_controller_gives_the_items_of_the_list);
    RUN(test_dialog_with_few_rows_is_as_high_as_its_rows);
    RUN(test_dialog_with_more_rows_than_the_room_shows_whole_rows_and_the_scrollbar);
    RUN(test_dialog_pages_its_rows_on_the_shoulder_buttons);
    RUN(test_dialog_keeps_its_height_when_the_cursor_goes_to_the_last_row);
    RUN(test_dialog_start_starts_the_wait_before_the_selected_row_scrolls);
    Fonts_unload();
    TTF_CloseFont(testFont);
    TTF_Quit();
    SDL_Quit();
    return test_summary();
}
