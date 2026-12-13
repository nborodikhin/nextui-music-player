#include "ui/page/screen_page.hpp"
#include "ui/about_page.hpp"

#include <SDL2/SDL_image.h>

#include <cstddef>
#include <span>
#include <string>

#include "qr_code_data.h"
#include "selfupdate.h"
#include "ui/app_update_page.hpp"
#include "ui/view/bitmap_view.hpp"
#include "ui/view/screen_view.hpp"
#include "ui/view/scroll_view.hpp"
#include "ui/view/text_view.hpp"
#include "ui/wifi_dialog_page.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ui_utils.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

using namespace input;

namespace {

constexpr const char* kLeftHints[]    = {"START", "CONTROLS", nullptr};
constexpr const char* kBackHints[]    = {"B", "BACK", nullptr};
constexpr const char* kUpdateHints[]  = {"B", "BACK", "A", "UPDATE", nullptr};
constexpr const char* kCheckHints[]   = {"B", "BACK", "A", "CHECK UPDATE", nullptr};
constexpr const char* kRestartHints[] = {"B", "BACK", "A", "RESTART", nullptr};

/** Returns the right hints of the state: the action of A, where the state has one. */
const char* const* getRightHints(UpdateUiState state) {
    switch (state) {
        case UPDATE_UI_AVAILABLE: return kUpdateHints;
        case UPDATE_UI_UNCHECKED:
        case UPDATE_UI_FAILED:    return kCheckHints;
        case UPDATE_UI_RESTART:   return kRestartHints;
        case UPDATE_UI_CHECKING:
        case UPDATE_UI_CURRENT:   break;
    }
    return kBackHints;
}

/**
 * Decodes a monochrome PNG from `size` bytes at `data` and paints its dark pixels in `color` on a
 * transparent background.
 * Returns: a new RGBA surface, or null when the image does not load
 */
SDL_Surface* loadTintedBitmap(const void* data, size_t size, SDL_Color color) {
    SDL_RWops* stream = SDL_RWFromConstMem(data, static_cast<int>(size));
    if (!stream) return nullptr;
    // IMG_Load_RW closes the stream
    SDL_Surface* loaded = IMG_Load_RW(stream, 1);
    if (!loaded) return nullptr;
    SDL_Surface* surface = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(loaded);
    if (!surface) return nullptr;

    const Uint32 foreground  = SDL_MapRGBA(surface->format, color.r, color.g, color.b, SDL_ALPHA_OPAQUE);
    const Uint32 transparent = SDL_MapRGBA(surface->format, 0, 0, 0, 0);
    SDL_LockSurface(surface);
    for (int y = 0; y < surface->h; y++) {
        Uint32* row = reinterpret_cast<Uint32*>(static_cast<Uint8*>(surface->pixels) + y * surface->pitch);
        for (int x = 0; x < surface->w; x++) {
            Uint8 r = 0;
            Uint8 g = 0;
            Uint8 b = 0;
            SDL_GetRGB(row[x], surface->format, &r, &g, &b);
            row[x] = r < 128 ? foreground : transparent;
        }
    }
    SDL_UnlockSurface(surface);
    return surface;
}

/** Lays out `view` in its measured size, centered in the width of `context`, with its top at `y`. */
int layoutCenteredLine(UiLayoutContext& context, UiView& view, int y, int maxHeight) {
    const int width           = context.getMaxSize().w;
    UiLayoutContext measuring = context.createMeasuringContext();
    const UiSize size         = measuring.layoutChild(view, SDL_Rect{0, 0, width, maxHeight}).getSize();
    // The same width as the measure, thus a text with an ellipsis does not render again
    context.layoutChild(view, SDL_Rect{(width - size.w) / 2, y, width, size.h});
    return size.h;
}

/** The body of About: the name of the app, the tagline, the state of the update and the QR code. */
class AboutBody final : public UiLayout {
public:
    AboutBody() {
        const SDL_Color primary = Theme_getColor(THEME_ROLE_PRIMARY, false);
        appName.setText(std::string("Music Player (") + SelfUpdate_getVersion() + ")");
        appName.setColor(primary);
        taglineFirst.setText("Your favorite tunes on the go,");
        taglineFirst.setColor(primary);
        taglineSecond.setText("powered by your gaming handheld.");
        taglineSecond.setColor(primary);
        qrCode.setBitmap(loadTintedBitmap(qr_code_png, sizeof(qr_code_png), primary));
    }

    void layout(UiLayoutContext& context) override {
        const UiSize body     = context.getMaxSize();
        const int smallHeight = TTF_FontHeight(Fonts_getSmall());
        layoutCenteredLine(context, appName, 0, TTF_FontHeight(Fonts_getLarge()));
        layoutCenteredLine(context, taglineFirst, SCALE1(30), smallHeight);
        layoutCenteredLine(context, taglineSecond, SCALE1(48), smallHeight);
        layoutCenteredLine(context, updateStatus, SCALE1(70), smallHeight);
        const int qrSize = SCALE1(75);
        const int qrTop  = SCALE1(70) + smallHeight + SCALE1(16);
        context.layoutChild(qrCode, SDL_Rect{(body.w - qrSize) / 2, qrTop, qrSize, qrSize});
        context.setSize(UiSize{body.w, qrTop + qrSize});
    }

    TextView updateStatus{Fonts_getSmall(), true};

private:
    TextView appName{Fonts_getLarge(), true};
    TextView taglineFirst{Fonts_getSmall(), true};
    TextView taglineSecond{Fonts_getSmall(), true};
    BitmapView qrCode;
};

class AboutPageImpl final : public ScreenPageImpl<AboutPage> {
public:
    AboutPageImpl() : ScreenPageImpl("About") {
        scrollView.setContent(&body);
        getScreenView().setScrollingContent(&scrollView, ContentMargins::SidesAndFoot, ScrollMarker::Scrollbar);
    }

    HelpId getHelpId() const override { return HELP_ABOUT; }

    std::span<const ButtonRequest> getButtonRequests() const override { return ScrollView::getButtonRequests(); }

    void onEnter() override {
        getScreenView().start();
        showUpdateState();
        getScheduler().runEachFrame([this] {
            SelfUpdate_update();
            showUpdateState();
        });
    }

    void resume() override { showUpdateState(); }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (scrollView.handleButton(event)) return true;
        if (event.isSingleButton(Button::A)) {
            // A acts on the state of now, not on the state of the last frame
            showUpdateState();
            activate();
            return true;
        }
        if (event.isSingleButton(Button::B)) {
            close();
            return true;
        }
        return false;
    }

private:
    void activate() {
        switch (shownState) {
            case UPDATE_UI_RESTART:
                // The new binary is on disk. The exit with the flag set lets launch.sh start it.
                SelfUpdate_requestRestart();
                getNavigator().exit();
                break;
            case UPDATE_UI_AVAILABLE: getNavigator().open(AppUpdatePage{}); break;
            case UPDATE_UI_UNCHECKED:
            case UPDATE_UI_FAILED:
                getNavigator().openForResult(WifiDialogPage{}, [](const bool& connected) {
                    if (connected) SelfUpdate_checkForUpdate();
                });
                break;
            case UPDATE_UI_CHECKING:
            case UPDATE_UI_CURRENT: break;
        }
    }

    /** Shows the status text and the hints of one snapshot of the update state. */
    void showUpdateState() {
        // One snapshot for the text and the hints: the check thread can change the state between them
        const SelfUpdateStatus status = SelfUpdate_getStatus();
        const UpdateUiState state     = SelfUpdate_uiState(&status);
        const std::string latest = status.latest_version;
        std::string text;
        ThemeRole role = THEME_ROLE_PRIMARY;
        switch (state) {
            case UPDATE_UI_UNCHECKED: break;
            case UPDATE_UI_CHECKING:
                text = "Checking for updates...";
                role = THEME_ROLE_SECONDARY;
                break;
            case UPDATE_UI_AVAILABLE:
                text = "Update available: " + latest;
                role = THEME_ROLE_STATUS_SUCCESS;
                break;
            case UPDATE_UI_CURRENT:
                text = "Up to date (latest version " + latest + ")";
                role = THEME_ROLE_SECONDARY;
                break;
            case UPDATE_UI_RESTART:
                text = "Update installed: " + latest;
                role = THEME_ROLE_STATUS_SUCCESS;
                break;
            case UPDATE_UI_FAILED:
                text = status.error_message[0] ? status.error_message : "Update check failed";
                role = THEME_ROLE_STATUS_ERROR;
                break;
        }
        body.updateStatus.setText(text);
        body.updateStatus.setColor(Theme_getColor(role, false));
        if (state != shownState || !hintsSet) getScreenView().getButtonHintsView().setHints(kLeftHints, getRightHints(state));
        hintsSet   = true;
        shownState = state;
    }

    AboutBody body;
    ScrollView scrollView;
    UpdateUiState shownState = UPDATE_UI_UNCHECKED;
    bool hintsSet            = false;
};

}  // namespace

std::unique_ptr<UiPageImplBase> AboutPage::createPageImpl() const {
    return std::make_unique<AboutPageImpl>();
}
