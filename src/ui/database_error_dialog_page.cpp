#include "ui/database_error_dialog_page.hpp"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "file_utils.h"

#include "ui/view/dialog_view.hpp"
#include "ui/view/multiline_text_view.hpp"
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
        .add(getSdcardRelativePath(logs) + "/music-player.txt", {.role = THEME_ROLE_SECONDARY});
}

SpannedText getNewerSchemaMessage(const DbInitFailure& failure) {
    SpannedText message;
    message.add("A newer version of the app made the database (version " + std::to_string(failure.file_version) +
                "). This app reads up to version " + std::to_string(failure.binary_version) +
                ".\nInstall the newer version of the app, or delete the database file to start again. A "
                "delete resets the settings and history.\n\n");
    char path[MAX_PATH];
    int length = userdata_snpath("music-player.db", path, sizeof(path));
    if (length < 0 || (size_t)length >= sizeof(path)) {
        return message.add("music-player.db", {.role = THEME_ROLE_SECONDARY});
    }
    std::string shown(sizeof(path) + sizeof("<SDCARD>"), '\0');
    if (!get_card_display_path(path, shown.data(), shown.size())) {
        return message.add(path, {.role = THEME_ROLE_SECONDARY});
    }
    shown.resize(strlen(shown.c_str()));
    return message.add(shown, {.role = THEME_ROLE_SECONDARY});
}

/** Returns true for a direction of the D-pad or of the analog stick, which scrolls the text. */
bool isDirection(Button button) {
    switch (button) {
        case Button::DpadUp:
        case Button::DpadDown:
        case Button::DpadLeft:
        case Button::DpadRight:
        case Button::AnalogUp:
        case Button::AnalogDown:
        case Button::AnalogLeft:
        case Button::AnalogRight:
            return true;
        default:
            return false;
    }
}

class DatabaseErrorDialogPageImpl final : public UiPageImpl<DatabaseErrorDialogPage> {
public:
    explicit DatabaseErrorDialogPageImpl(const DbInitFailure& failure)
        : UiPageImpl(PageKind::Dialog),
          dialog(SCALE1(300), DialogView::Alignment::Left, Fonts_getMedium(), Fonts_getSmall()),
          message(Fonts_getSmall()) {
        if (failure.kind == DB_INIT_FAILURE_NEWER_SCHEMA) {
            dialog.setTitle("Database version mismatch");
            message.setText(getNewerSchemaMessage(failure));
        } else {
            dialog.setTitle("Cannot open the database");
            message.setText(getOpenFailureMessage());
        }
        dialog.setContent(&message);
        dialog.setHint("Press any button to exit");
    }

    std::span<const ButtonRequest> getButtonRequests() const override { return DialogView::getButtonRequests(); }

    void layout(UiLayoutContext& context) override { context.layoutChild(dialog, context.getMaxRect()); }

    bool onRawEvent(const RawEvent& event) override {
        // A direction scrolls the text, and each other button closes the dialog
        if (const auto* typedEvent = std::get_if<event::ButtonPressed>(&event.kind)) {
            if (!isDirection(typedEvent->button)) close();
        }
        // A media key goes on to the earphone buttons of the global handler
        return isButtonEvent(event);
    }

    bool onButtonEvent(const ButtonEvent& event) override { return dialog.handleButton(event); }

private:
    DialogView dialog;
    MultilineTextView message;
};

}  // namespace

std::unique_ptr<UiPageImplBase> DatabaseErrorDialogPage::createPageImpl() const {
    return std::make_unique<DatabaseErrorDialogPageImpl>(failure);
}
