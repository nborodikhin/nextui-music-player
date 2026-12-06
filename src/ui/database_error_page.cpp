#include "ui/page/screen_page.hpp"
#include "ui/database_error_page.hpp"

#include <cstdlib>
#include <memory>
#include <string>

#include "file_utils.h"
#include "selfupdate.h"
#include "toast.h"

#include "ui/confirm_dialog_page.hpp"
#include "ui/view/multiline_text_view.hpp"
#include "ui/view/screen_view.hpp"
#include "ui/view/scroll_view.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"

using namespace input;

namespace {

constexpr const char* kRightHints[]           = {"X", "DELETE", "B", "EXIT", nullptr};
constexpr const char* kRightHintsWithoutFile[] = {"B", "EXIT", nullptr};

/** How long the toast of a failed delete shows before the app exits */
constexpr uint32_t kDeleteFailureMs = 3000;

/** The style of a path in a message: one step smaller, thus a long path takes fewer lines */
constexpr SpanStyle kPathStyle = {.role = THEME_ROLE_SECONDARY, .size = -1};

/**
 * Returns the message for a failure other than a newer schema. The log file is in LOGS_PATH, which
 * NextUI sets. Without LOGS_PATH, the message names the log of the app.
 */
SpannedText getOpenFailureMessage() {
    SpannedText message;
    message.addLine("The SD card can be damaged or full.");
    const char* logs = getenv("LOGS_PATH");
    if (!logs || !logs[0]) return message.add("See the log of the app for the cause.");

    return message.addLine("See the log file for the cause:")
        .add(getCardDisplayPath(std::string(logs) + "/music-player.txt"), kPathStyle);
}

SpannedText getNewerSchemaMessage(const DbInitFailure& failure) {
    std::unique_ptr<char, decltype(&free)> path(userdata_path("music-player.db"), &free);
    return SpannedText()
        .addLine("A newer version of the DB is detected (" + std::to_string(failure.file_version) + " vs " +
                 std::to_string(failure.binary_version) + ").")
        .br()
        .addLine("Update Music Player, or delete the database to start fresh. A delete resets the settings and "
                 "history.")
        .br()
        .add(getCardDisplayPath(path.get()), kPathStyle);
}

class DatabaseErrorPageImpl final : public ScreenPageImpl<DatabaseErrorPage> {
public:
    explicit DatabaseErrorPageImpl(const DbInitFailure& failure)
        : ScreenPageImpl(failure.kind == DB_INIT_FAILURE_NEWER_SCHEMA ? "Database version mismatch"
                                                                      : "Cannot open the database"),
          canDelete(failure.file_exists),
          message(Fonts_getMedium()) {
        message.setText(failure.kind == DB_INIT_FAILURE_NEWER_SCHEMA ? getNewerSchemaMessage(failure)
                                                                     : getOpenFailureMessage());
        getScreenView().getButtonHintsView().setHints(nullptr, canDelete ? kRightHints : kRightHintsWithoutFile);
        scrollView.setLineHeight(Fonts_getMetric(Fonts_getMedium(), FONT_METRIC_LINE_HEIGHT));
        scrollView.setContent(&message);
        getScreenView().setScrollingContent(&scrollView, ContentMargins::SidesAndFoot, ScrollMarker::Scrollbar);
    }

    std::span<const ButtonRequest> getButtonRequests() const override { return ScrollView::getButtonRequests(); }

    void onEnter() override { getScreenView().start(); }

    bool onRawEvent(const RawEvent& event) override {
        // The page takes each button, thus the global handler opens no Quit dialog over it. A media
        // key goes on to the earphone buttons of the global handler.
        return isButtonEvent(event);
    }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (deleteFailed) return true;
        if (scrollView.handleButton(event)) return true;
        if (event.isSingleButton(Button::B)) {
            close();
            return true;
        }
        if (canDelete && event.isSingleButton(Button::X)) {
            getNavigator().openForResult(
                ConfirmDialogPage("Delete the database?", "The settings and the history reset. The app restarts."),
                [this](const bool& yes) {
                    if (yes) deleteDatabase();
                });
            return true;
        }
        return true;
    }

private:
    /** Deletes the database and closes the page for a restart, or shows the failure and then closes. */
    void deleteDatabase() {
        if (Db_deleteDatabaseFile()) {
            SelfUpdate_requestRestart();
            close();
            return;
        }
        deleteFailed = true;
        Toast_show("Cannot delete the database", kDeleteFailureMs);
        getScheduler().postDelayed([this] { close(); }, kDeleteFailureMs);
    }

    bool canDelete;
    bool deleteFailed = false;
    MultilineTextView message;
    ScrollView scrollView;
};

}  // namespace

std::unique_ptr<UiPageImplBase> DatabaseErrorPage::createPageImpl() const {
    return std::make_unique<DatabaseErrorPageImpl>(failure);
}
