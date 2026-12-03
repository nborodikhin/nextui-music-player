#include "ui/database_error_dialog_page.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <string>

#include "file_utils.h"

#include "ui/view/dialog_view.hpp"
#include "ui/view/multiline_text_view.hpp"
#include "ui/view/scroll_indicator_view.hpp"
#include "ui/view/scroll_view.hpp"
#include "ui/view/ui_layout.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

using namespace input;

namespace {

/** Returns `path` relative to the SD card, or `path` when it is not on the SD card. */
std::string getSdcardRelativePath(const char* path) {
    const size_t sdcardLength = strlen(SDCARD_PATH);
    if (strncmp(path, SDCARD_PATH, sdcardLength) == 0 && path[sdcardLength] == '/') path += sdcardLength + 1;
    return path;
}

/**
 * Returns the message for a failure other than a newer schema. The log file is in LOGS_PATH, which
 * NextUI sets. Without LOGS_PATH, the message names the log of the app.
 */
SpannedText getOpenFailureMessage() {
    SpannedText message;
    message.add("The SD card can be damaged or full.\n");
    const char* logs = getenv("LOGS_PATH");
    if (!logs || !logs[0]) return message.add("See the log of the app for the cause.");

    return message.add("See the log file for the cause:\n")
        .add(getSdcardRelativePath(logs) + "/music-player.txt", THEME_ROLE_SECONDARY);
}

SpannedText getNewerSchemaMessage(const DbInitFailure& failure) {
    SpannedText message;
    message.add("A newer version of the app made the database (version " + std::to_string(failure.file_version) +
                "). This app reads up to version " + std::to_string(failure.binary_version) +
                ".\nInstall the newer version of the app, or delete the database file to start again. A "
                "delete resets the settings and history.\n\n");
    char path[MAX_PATH];
    int length = userdata_snpath("music-player.db", path, sizeof(path));
    if (length < 0 || (size_t)length >= sizeof(path)) return message.add("music-player.db", THEME_ROLE_SECONDARY);
    std::string shown(sizeof(path) + sizeof("<SDCARD>"), '\0');
    if (!get_card_display_path(path, shown.data(), shown.size())) return message.add(path, THEME_ROLE_SECONDARY);
    shown.resize(strlen(shown.c_str()));
    return message.add(shown, THEME_ROLE_SECONDARY);
}

/** Returns the button of a press, a release or a cancel, or nothing for another event. */
std::optional<Button> getButton(const RawEvent& event) {
    if (const auto* typedEvent = std::get_if<event::ButtonPressed>(&event.kind)) return typedEvent->button;
    if (const auto* typedEvent = std::get_if<event::ButtonReleased>(&event.kind)) return typedEvent->button;
    if (const auto* typedEvent = std::get_if<event::ButtonCancel>(&event.kind)) return typedEvent->button;
    return std::nullopt;
}

bool isDpadButton(Button button) {
    return button == Button::DpadUp || button == Button::DpadDown || button == Button::DpadLeft ||
           button == Button::DpadRight;
}

/**
 * The message, as high as its text up to the room that the dialog gives. A text that is higher
 * scrolls, and keeps the room of the down indicator under the part that shows.
 */
class MessageView : public UiLayout {
public:
    explicit MessageView(TTF_Font* font) : text(font) { scrollView.setContent(&text); }

    void layout(UiLayoutContext& context) override {
        const UiSize space        = context.getMaxSize();
        UiLayoutContext measuring = context.createMeasuringContext();
        const int textHeight      = measuring.layoutChild(text, SDL_Rect{0, 0, space.w, space.h}).getSize().h;
        overflows                 = textHeight > space.h;
        // A scrolled text shows whole lines, and moves by one line
        const int lineHeight      = text.getLineHeight();
        scrollView.setLineHeight(lineHeight);
        const int shownHeight =
            overflows ? std::max(0, space.h - reservedBottom) / lineHeight * lineHeight : textHeight;
        scrollRect = context.layoutChild(scrollView, SDL_Rect{0, 0, space.w, shownHeight}).getScreenRect();
        context.setSize(UiSize{space.w, overflows ? space.h : textHeight});
    }

    MultilineTextView text;
    ScrollView scrollView;
    /** True when the text is higher than the room, after the last layout */
    bool overflows = false;
    /** The rectangle of the part of the text that shows, on the screen, after the last layout */
    SDL_Rect scrollRect = {0, 0, 0, 0};
    /** The height of the down indicator, which the text keeps free while it scrolls */
    int reservedBottom = 0;
};

class DatabaseErrorDialogPageImpl final : public UiPageImpl<DatabaseErrorDialogPage> {
public:
    explicit DatabaseErrorDialogPageImpl(const DbInitFailure& failure)
        : UiPageImpl(PageKind::Dialog),
          dialog(SCALE1(300), DialogView::Alignment::Left, Fonts_getMedium(), Fonts_getSmall()),
          message(Fonts_getSmall()) {
        if (failure.kind == DB_INIT_FAILURE_NEWER_SCHEMA) {
            dialog.setTitle("Database version mismatch");
            message.text.setText(getNewerSchemaMessage(failure));
        } else {
            dialog.setTitle("Cannot open the database");
            message.text.setText(getOpenFailureMessage());
        }
        dialog.setContent(&message);
        dialog.setHint("Press any button to exit");
    }

    std::span<const ButtonRequest> getButtonRequests() const override { return ScrollView::getButtonRequests(); }

    void layout(UiLayoutContext& context) override {
        const SDL_Rect wholeScreen    = context.getMaxRect();
        UiLayoutContext upMeasuring   = context.createMeasuringContext();
        UiLayoutContext downMeasuring = context.createMeasuringContext();
        const UiSize upSize           = upMeasuring.layoutChild(scrollUpView, wholeScreen).getSize();
        const UiSize downSize         = downMeasuring.layoutChild(scrollDownView, wholeScreen).getSize();
        message.reservedBottom        = downSize.h;
        context.layoutChild(dialog, wholeScreen);

        const SDL_Rect shown = message.scrollRect;
        const int centerX    = shown.x + shown.w / 2;
        context.layoutChild(scrollUpView, SDL_Rect{centerX - upSize.w / 2, shown.y - upSize.h, upSize.w, upSize.h});
        context.layoutChild(scrollDownView,
                            SDL_Rect{centerX - downSize.w / 2, shown.y + shown.h, downSize.w, downSize.h});
        // The compositor reads the visibility after the layout
        scrollUpView.setVisible(message.scrollView.canScrollUp());
        scrollDownView.setVisible(message.scrollView.canScrollDown());
    }

    bool onRawEvent(const RawEvent& event) override {
        // While the text scrolls, the D-pad goes on to the button events, which scroll it
        const std::optional<Button> button = getButton(event);
        if (message.overflows && button && isDpadButton(*button)) return false;
        if (isButtonPressedEvent(event)) close();
        // A media key goes on to the earphone buttons of the global handler
        return isButtonEvent(event);
    }

    bool onButtonEvent(const ButtonEvent& event) override { return message.scrollView.handleButton(event); }

private:
    ScrollIndicatorView scrollUpView{ScrollIndicatorView::Direction::Up};
    ScrollIndicatorView scrollDownView{ScrollIndicatorView::Direction::Down};
    DialogView dialog;
    MessageView message;
};

}  // namespace

std::unique_ptr<UiPageImplBase> DatabaseErrorDialogPage::createPageImpl() const {
    return std::make_unique<DatabaseErrorDialogPageImpl>(failure);
}
