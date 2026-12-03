#include "ui/view/download_progress_view.hpp"

#include <algorithm>
#include <cstdio>

#include "ui/view/ui_layout_context.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

namespace {

void formatSpeed(char* buf, size_t size, int bytesPerSec) {
    if (bytesPerSec <= 0) {
        std::snprintf(buf, size, "0 B/s");
    } else if (bytesPerSec < 1024) {
        std::snprintf(buf, size, "%d B/s", bytesPerSec);
    } else if (bytesPerSec < 1024 * 1024) {
        std::snprintf(buf, size, "%.1f KB/s", bytesPerSec / 1024.0);
    } else {
        std::snprintf(buf, size, "%.1f MB/s", bytesPerSec / (1024.0 * 1024.0));
    }
}

void formatEta(char* buf, size_t size, int seconds) {
    if (seconds <= 0) {
        buf[0] = '\0';
    } else if (seconds < 60) {
        std::snprintf(buf, size, "%ds", seconds);
    } else if (seconds < 3600) {
        std::snprintf(buf, size, "%dm%ds", seconds / 60, seconds % 60);
    } else {
        std::snprintf(buf, size, "%dh%dm", seconds / 3600, (seconds % 3600) / 60);
    }
}

}  // namespace

DownloadProgressView::DownloadProgressView() : infoText(Fonts_getSmall(), true) {
    infoText.setColor(Theme_getColor(THEME_ROLE_SECONDARY, false));
}

void DownloadProgressView::setProgress(int percent, int speedBps, int etaSec) {
    char speed[32];
    char eta[32];
    char info[96];
    formatSpeed(speed, sizeof(speed), speedBps);
    formatEta(eta, sizeof(eta), etaSec);
    if (eta[0]) {
        std::snprintf(info, sizeof(info), "%d%%  %s  ETA %s", percent, speed, eta);
    } else {
        std::snprintf(info, sizeof(info), "%d%%  %s", percent, speed);
    }
    track.setPercent(percent);
    infoText.setText(info);
}

void DownloadProgressView::setSelected(bool selected) {
    track.setSelected(selected);
    infoText.setColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
}

void DownloadProgressView::layout(UiLayoutContext& context) {
    TTF_Font* font   = Fonts_getSmall();
    const UiSize max = context.getMaxSize();
    const int barW   = SCALE1(50);
    const int gap    = SCALE1(6);
    const int textH  = TTF_FontHeight(font);
    // The text is mostly figures, thus the track centers on the digit height. It keeps the
    // thickness of the x-height, as each mark beside text does.
    const int barH   = Fonts_getMetric(font, FONT_METRIC_X_HEIGHT);
    const int digitH = Fonts_getMetric(font, FONT_METRIC_DIGIT_HEIGHT);
    const int barY   = Fonts_getMetric(font, FONT_METRIC_ASCENT) - digitH + (digitH - barH) / 2;
    context.setSize(UiSize{max.w, textH});
    context.layoutChild(track, SDL_Rect{0, barY, barW, barH});
    context.layoutChild(infoText, SDL_Rect{barW + gap, 0, std::max(0, max.w - barW - gap), textH});
}
