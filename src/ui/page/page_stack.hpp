#ifndef __UI_PAGE_STACK_HPP__
#define __UI_PAGE_STACK_HPP__

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "input/button_detector.hpp"
#include "input/common_button_handler.hpp"
#include "input/input_manager.hpp"
#include "ui/page/activity_clock.hpp"
#include "ui/page/page_context.hpp"
#include "ui/view/ui_size.hpp"
#include "ui/page/ui_page.hpp"
#include "ui/view/snapshot_view.hpp"
#include "ui/view/ui_compositor.hpp"

/**
 * Holds the open pages, gives the input to the top page, and applies the navigation commands at
 * the end of the frame. run() operates it in the frame loop of the app. The frame steps are
 * public, thus a host test can operate a stack with no display.
 */
class PageStack final : public PageNavigator {
public:
    explicit PageStack(input::PlaybackControl& playback);
    ~PageStack();

    PageStack(const PageStack&)            = delete;
    PageStack& operator=(const PageStack&) = delete;

    /**
     * Runs a stack with `page` at the bottom. Returns when the bottom page closes, or at a quit. A
     * stack can run inside a legacy module that a legacy page of another stack runs. Returns at
     * once when a stop signal came before the call.
     */
    static void run(const UiPage& page, DisplayContext* display);

    /**
     * Sets the functions that open the dialogs of the global buttons. `openHelp` gets the help id
     * of the top page, and the stack calls it only for a page that has controls help.
     */
    void setDialogOpeners(std::function<void(HelpId)> openHelp, std::function<void()> openQuit);

    /**
     * Sets the function that the stack calls when a fullscreen page opens or closes, thus the
     * screen changes. A dialog does not change the screen.
     */
    void setScreenChangeCallback(std::function<void()> callback) { onScreenChange = std::move(callback); }

    /** Puts `page` at the bottom, and gives it its context and onEnter(). */
    void start(std::unique_ptr<UiPageImplBase> page, const UiScreenInfo& screen);

    /** Gives the facts of a new screen to each context, and gives each page its context again. */
    void setScreen(const UiScreenInfo& screen);

    /** Starts a frame at `frameTime`. Only the top page gets the frame and its active time. */
    void startFrame(uint32_t frameTime);

    /** The time from the last frame to the next frame does not count as active time of the top page. */
    void onActivityGap();

    /** Pauses and resumes the top page. The sleep does not count as active time. */
    void onWakeFromSleep();

    /** Call before each poll of the pad. */
    void beginPoll();

    /** Returns the listener of the raw events of a poll. */
    input::RawEventListener& getRawInput() { return rawInput; }

    /** Gives the time of the frame to the detector of the buttons. */
    void tickInput();

    /** Ticks the pages that run in the frame: onTick(), then the frame callbacks and the expired tasks. */
    void tickPages();

    /** Sets the color that a dialog puts over the page under it. */
    void setDimColor(SDL_Color color) { dimColor = color; }

    /**
     * Lays out the top page. A dialog shows over a dimmed snapshot of the page under it, thus
     * that page is not laid out while it is paused. The stack takes the snapshot when the dialog
     * first becomes the top, and again after a screen of a new size. The dialog keeps it until it
     * closes. The snapshot is on the regular surface. While a dialog is the top, its views use the
     * regular surface and the layers above it.
     */
    void layout(UiCompositor& compositor);

    /** Applies the navigation command of the frame. */
    void endFrame();

    /** Closes each page from the top down with no result. */
    void closeAll();

    bool isDone() const { return entries.empty(); }

    bool isDialogOnTop() const;

    /** Returns the top page, or nullptr when the stack is done. */
    UiPageImplBase* getTop() const { return entries.empty() ? nullptr : entries.back().page.get(); }

    input::CommonButtonHandler& getCommonButtonHandler() { return commonButtonHandler; }

    /** Returns true one time after the stack applied exit(). The caller sets the quit flag. */
    bool takeQuitRequest();

    /** Returns the legacy module that the top page asked to run, and forgets it. */
    std::function<ModuleExitReason(DisplayContext*)> takeLegacyModule();

    /**
     * Closes the legacy page after its module returned with `reason`, and resumes the page under
     * it. The page that opened the legacy page gets its result before it resumes, except after
     * MODULE_EXIT_QUIT.
     */
    void completeLegacyModule(ModuleExitReason reason);

    void exit() override;
    void runLegacyModule(std::function<ModuleExitReason(DisplayContext*)> module) override;

protected:
    void queueOpen(std::unique_ptr<UiPageImplBase> page) override;
    void queueClose(UiPageImplBase& page, std::function<void()> deliver) override;

private:
    struct Command {
        enum class Kind : uint8_t { Open, Close, Exit };
        Kind kind;
        std::unique_ptr<UiPageImplBase> page;
        std::function<void()> deliver;
    };

    /** Gives each raw event to the input manager, and then to the detector. */
    class RawEventFanOut : public input::RawEventListener {
    public:
        explicit RawEventFanOut(PageStack& stack) : stack(stack) {}
        bool onRawEvent(const input::RawEvent& event) override;

    private:
        PageStack& stack;
    };

    /** Returns false and keeps no command when the frame already has one. */
    bool acceptCommand();
    void apply(Command command);
    /** Tells each page that a full-screen page hides, from the top down. */
    void hideCoveredPages();
    void push(std::unique_ptr<UiPageImplBase> page);
    void pop(std::function<void()> deliver);
    /** Gives the input to the new top page. */
    void connectTop();
    /** What the stack keeps for one open page */
    struct PageEntry {
        std::unique_ptr<PageContext> context;
        ActivityClock clock;
        /** The dimmed page under a dialog. A full-screen page has none. */
        std::unique_ptr<SnapshotView> snapshot;
        UiSize snapshotSize{};
        // The last member, thus a page is destroyed before its context
        std::unique_ptr<UiPageImplBase> page;
    };

    /** Takes the snapshot of the page under the top dialog. */
    void takeSnapshot(UiCompositor& compositor);

    input::CommonButtonHandler commonButtonHandler;
    input::InputManager manager;
    std::unique_ptr<input::ButtonDetector> detector;
    RawEventFanOut rawInput;
    const UiScreenInfo* screen = nullptr;
    std::vector<PageEntry> entries;
    std::optional<Command> pending;
    /** The frame has a command, thus the stack ignores a later one */
    bool frameHasCommand = false;
    bool quitRequested   = false;
    std::function<ModuleExitReason(DisplayContext*)> legacyModule;
    std::function<void(HelpId)> openHelp;
    std::function<void()> openQuit;
    std::function<void()> onScreenChange;
    uint32_t frameTime = 0;
    SDL_Color dimColor{};
};

#endif
