// Host tests for src/ui/podcast_episodes_page.cpp - download-state badges,
// played badge and "Played" subtitle composition, and 250 ms status polling.

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "background.h"
#include "input/common_button_handler.hpp"
#include "module_podcast.h"
#include "podcast.h"
#include "podcast_session.h"
#include "test.h"
#include "toast.h"
#include "ui/page/page_stack.hpp"
#include "ui/podcast_episodes_page.hpp"
#include "ui/view/button_hints_view.hpp"
#include "ui/view/icon_view.hpp"
#include "ui/view/status_group_view.hpp"
#include "ui/view/text_view.hpp"
#include "ui/view/ui_compositor.hpp"
#include "ui_fonts.h"
#include "ui_icons.h"
#include "ui_layers.h"
#include "ui_podcast.h"
#include "ui_theme.h"
#include "wifi.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

namespace {

std::vector<std::string> lastRightHints;

std::string rightHintFor(const std::string& button) {
    for (size_t i = 0; i + 1 < lastRightHints.size(); i += 2) {
        if (lastRightHints[i] == button) return lastRightHints[i + 1];
    }
    return {};
}

struct FakeEpisode {
    PodcastEpisode ep{};
    int dlState     = -1;
    int dlProgress  = 0;
    bool fileExists = false;
};

struct FakePodcast {
    PodcastFeed feed{};
    std::vector<FakeEpisode> episodes;
    bool active         = false;
    int getEpisodeCalls = 0;

    void reset() {
        feed = PodcastFeed{};
        std::snprintf(feed.feed_url, sizeof(feed.feed_url), "https://example.com/feed.xml");
        std::snprintf(feed.feed_id, sizeof(feed.feed_id), "0123456789abcdef");
        std::snprintf(feed.title, sizeof(feed.title), "Test Show");
        episodes.clear();
        active          = false;
        getEpisodeCalls = 0;
        lastRightHints.clear();
    }

    int addEpisode(const char* guid, const char* title, int durationSec, uint32_t pubDate,
                   int progressSec, bool isNew, bool fileExists, int dlState = -1, int dlProgress = 0) {
        FakeEpisode fe;
        std::snprintf(fe.ep.guid, sizeof(fe.ep.guid), "%s", guid);
        std::snprintf(fe.ep.title, sizeof(fe.ep.title), "%s", title);
        fe.ep.duration_sec = durationSec;
        fe.ep.pub_date     = pubDate;
        fe.ep.progress_sec = progressSec;
        fe.ep.is_new       = isNew;
        fe.ep.downloaded   = fileExists;
        fe.fileExists      = fileExists;
        fe.dlState         = dlState;
        fe.dlProgress      = dlProgress;
        episodes.push_back(fe);
        feed.episode_count = static_cast<int>(episodes.size());
        return feed.episode_count - 1;
    }
};

FakePodcast fake;

FakeEpisode* findByGuid(const char* guid) {
    if (!guid) return nullptr;
    for (FakeEpisode& fe : fake.episodes) {
        if (std::strcmp(fe.ep.guid, guid) == 0) return &fe;
    }
    return nullptr;
}

}  // namespace

extern "C" void UiLayer_clear(UiLayer) {}
extern "C" void UiLayer_blit(SDL_Surface*, int, int, UiLayer) {}

StatusGroupView::StatusGroupView(DrawGroup drawGroup, ReadValues readValues)
    : drawGroup(drawGroup), readValues(readValues) {}

void StatusGroupView::layout(UiLayoutContext& context) {
    dirty = false;
    context.setSize(UiSize{0, SCALE1(PILL_SIZE)});
}

void ButtonHintsView::setHints(const char* const* leftHints, const char* const* rightHints) {
    left  = leftHints;
    right = rightHints;
    lastRightHints.clear();
    if (rightHints) {
        for (const char* const* p = rightHints; *p; p++) lastRightHints.emplace_back(*p);
    }
}

void ButtonHintsView::layout(UiLayoutContext& context) {
    dirty = false;
    context.setSize(UiSize{context.getMaxSize().w, SCALE1(PILL_SIZE)});
}

extern "C" void Background_stopAll(void) {}
extern "C" BackgroundPlayerType Background_getActive(void) { return BG_NONE; }
extern "C" void Background_setActive(BackgroundPlayerType) {}
extern "C" bool Background_isPlaying(void) { return false; }
extern "C" void Background_frameTick(bool) {}

extern "C" ModuleExitReason PodcastModule_runPlaying(DisplayContext*) { return MODULE_EXIT_TO_MENU; }

extern "C" PodcastStartResult PodcastSession_start(const char*, const char*) { return PODCAST_START_PLAYING; }
extern "C" bool PodcastSession_isActive(void) { return fake.active; }

extern "C" ToastToken Toast_show(const char*, uint32_t) { return ToastToken{}; }
extern "C" ToastToken Toast_showScreenBound(const char*, uint32_t) { return ToastToken{}; }
extern "C" bool Toast_isShowing(ToastToken) { return false; }
extern "C" void Toast_dismiss(ToastToken) {}
extern "C" void Toast_init(DisplayContext*) {}
extern "C" void Toast_quit(void) {}
extern "C" void Toast_tick(void) {}
extern "C" void Toast_screenChanged(void) {}

extern "C" bool Wifi_isConnected(void) { return true; }
extern "C" bool Wifi_isEnabled(void) { return true; }
extern "C" void Wifi_enable(void) {}
extern "C" void Wifi_startConnect(bool) {}
extern "C" WifiConnectState Wifi_getConnectState(void) { return WIFI_CONNECT_CONNECTED; }
extern "C" bool Wifi_ensureConnected(SDL_Surface*, int) { return true; }

extern "C" void Podcast_update(void) {}
extern "C" PodcastFeed* Podcast_getSubscription(int index) {
    return index == 0 ? &fake.feed : nullptr;
}
extern "C" PodcastEpisode* Podcast_getEpisode(int feedIndex, int episodeIndex) {
    fake.getEpisodeCalls++;
    if (feedIndex != 0 || episodeIndex < 0 || episodeIndex >= static_cast<int>(fake.episodes.size())) {
        return nullptr;
    }
    return &fake.episodes[static_cast<size_t>(episodeIndex)].ep;
}
extern "C" int Podcast_getEpisodeDownloadStatus(const char* feedUrl, const char* guid, int* progressOut) {
    if (!feedUrl || std::strcmp(feedUrl, fake.feed.feed_url) != 0) {
        if (progressOut) *progressOut = 0;
        return -1;
    }
    FakeEpisode* fe = findByGuid(guid);
    if (!fe) {
        if (progressOut) *progressOut = 0;
        return -1;
    }
    if (progressOut) *progressOut = fe->dlProgress;
    return fe->dlState;
}
extern "C" bool Podcast_episodeFileExists(PodcastFeed* feed, int episodeIndex) {
    if (feed != &fake.feed || episodeIndex < 0 || episodeIndex >= static_cast<int>(fake.episodes.size())) {
        return false;
    }
    return fake.episodes[static_cast<size_t>(episodeIndex)].fileExists;
}
extern "C" void Podcast_formatDuration(char* buf, int seconds) {
    if (seconds <= 0) {
        std::strcpy(buf, "--:--");
        return;
    }
    const int h = seconds / 3600;
    const int m = (seconds % 3600) / 60;
    const int s = seconds % 60;
    if (h > 0) {
        std::snprintf(buf, 16, "%d:%02d:%02d", h, m, s);
    } else {
        std::snprintf(buf, 16, "%02d:%02d", m, s);
    }
}
// The worker runs while the queue holds an episode that waits or downloads
extern "C" bool Podcast_isDownloading(void) {
    for (const FakeEpisode& fe : fake.episodes) {
        if (fe.dlState == PODCAST_DOWNLOAD_PENDING || fe.dlState == PODCAST_DOWNLOAD_DOWNLOADING) return true;
    }
    return false;
}
extern "C" bool Podcast_checkRefreshCompleted(void) { return false; }
extern "C" void Podcast_invalidateEpisodeCache(void) {}
extern "C" void Podcast_saveSubscriptions(void) {}
extern "C" int Podcast_cancelEpisodeDownload(const char*, const char* guid) {
    if (FakeEpisode* fe = findByGuid(guid)) {
        fe->dlState    = -1;
        fe->dlProgress = 0;
        return 0;
    }
    return -1;
}
extern "C" void Podcast_clearNewFlag(int, int) {}
extern "C" void Podcast_updateContinueListening(const char*, const char*, const char*, const char*, const char*,
                                                const char*) {}
extern "C" int Podcast_queueDownload(PodcastFeed*, int episodeIndex) {
    if (episodeIndex < 0 || episodeIndex >= static_cast<int>(fake.episodes.size())) return -1;
    fake.episodes[static_cast<size_t>(episodeIndex)].dlState = PODCAST_DOWNLOAD_PENDING;
    return 0;
}
extern "C" void Podcast_saveProgress(const char*, const char* guid, int positionSec) {
    if (FakeEpisode* fe = findByGuid(guid)) fe->ep.progress_sec = positionSec;
}
extern "C" void Podcast_markAsPlayed(const char*, const char* guid) {
    if (FakeEpisode* fe = findByGuid(guid)) fe->ep.progress_sec = -1;
}
extern "C" void Podcast_removeContinueListening(const char*, const char*) {}
extern "C" void Podcast_flushProgress(void) {}
extern "C" bool Podcast_isRefreshing(void) { return false; }
extern "C" int Podcast_startRefreshFeed(int) { return 0; }
extern "C" SDL_Surface* Podcast_getEpisodeHeaderArt(const char*, int) { return nullptr; }

namespace {

class NoPlayback : public input::PlaybackControl {
public:
    void togglePlayback() override {}
    void skipTrack(bool) override {}
    void changeVolume(int) override {}
};

constexpr int kScreenW = SCALE1(320);
constexpr int kScreenH = SCALE1(320);

struct PageFixture {
    SDL_Surface* screen = SDL_CreateRGBSurfaceWithFormat(0, kScreenW, kScreenH, 32, SDL_PIXELFORMAT_ARGB8888);
    UiCompositor compositor;
    NoPlayback playback;
    PageStack stack{playback};
    uint32_t now = 0;

    PageFixture() {
        compositor.setLayerMode(UiLayerMode::SurfaceOnly);
        compositor.setScreen(screen);
        stack.start(PodcastEpisodesPage{0}.createPageImpl(), compositor);
        stack.startFrame(now);
        frame();
    }

    ~PageFixture() {
        stack.closeAll();
        if (screen) SDL_FreeSurface(screen);
    }

    void frame(uint32_t stepMs = 16) {
        stack.tickInput();
        stack.tickPages();
        stack.layout(compositor);
        compositor.drawFrame();
        stack.endFrame();
        stack.beginPoll();
        now += stepMs;
        stack.startFrame(now);
    }

    void waitMs(uint32_t ms) {
        for (uint32_t elapsed = 0; elapsed < ms; elapsed += 16) frame(16);
    }

    void tap(input::Button button) {
        stack.getRawInput().onRawEvent({now, input::event::ButtonPressed{button}});
        frame();
        stack.getRawInput().onRawEvent({now, input::event::ButtonReleased{button}});
        frame();
    }
};

uint32_t pixelAt(const SDL_Surface* surface, int x, int y) {
    return *(reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(surface->pixels) + y * surface->pitch) + x);
}

bool rectsEqual(const SDL_Surface* a, const SDL_Rect& ra, const SDL_Surface* b, const SDL_Rect& rb) {
    if (ra.w != rb.w || ra.h != rb.h) return false;
    for (int y = 0; y < ra.h; y++) {
        for (int x = 0; x < ra.w; x++) {
            if (pixelAt(a, ra.x + x, ra.y + y) != pixelAt(b, rb.x + x, rb.y + y)) return false;
        }
    }
    return true;
}

SDL_Surface* renderIconOnBg(IconId id, uint32_t bgPacked) {
    const int sz      = SCALE1(14);
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, sz, sz, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_FillRect(surf, nullptr, bgPacked);
    UiCompositor comp;
    comp.setLayerMode(UiLayerMode::SurfaceOnly);
    comp.setScreen(surf);
    std::unique_ptr<PageContext> ctx = PageContext::create(comp);
    IconView icon(id);
    icon.setColor(Theme_getColor(THEME_ROLE_PRIMARY, false));
    comp.beginLayout(*ctx).layoutChild(icon, SDL_Rect{0, 0, sz, sz});
    comp.drawFrame();
    return surf;
}

int episodeListTopY() {
    const int listTop  = SCALE1(PADDING + PILL_SIZE);
    const int summaryH = TTF_FontHeight(Fonts_getMedium()) + SCALE1(1) + 2 * SCALE1(2);
    return listTop + summaryH;
}

SDL_Rect episodeRowRect(int visibleRow) {
    const int rowH = SCALE1(PILL_SIZE) * 3 / 2;
    const int x    = SCALE1(PADDING);
    const int w    = kScreenW - 2 * SCALE1(PADDING);
    const int y    = episodeListTopY() + visibleRow * rowH;
    return SDL_Rect{x, y, w, rowH};
}

SDL_Rect badgeRect(const SDL_Rect& rowRect, int indexFromRight) {
    const int iconSize = SCALE1(14);
    const int gap      = SCALE1(2);
    const int pad      = SCALE1(BUTTON_PADDING);
    const int x        = rowRect.x + rowRect.w - pad - iconSize - indexFromRight * (iconSize + gap);
    const int y        = rowRect.y + (rowRect.h - iconSize) / 2;
    return SDL_Rect{x, y, iconSize, iconSize};
}

bool badgeMatches(SDL_Surface* screen, const SDL_Rect& rowRect, int indexFromRight, IconId expected, bool onBand) {
    const uint32_t bg = Theme_getPackedColor(onBand ? THEME_ROLE_BAND_BACKGROUND : THEME_ROLE_PAGE_BACKGROUND, false);
    SDL_Surface* ref  = renderIconOnBg(expected, bg);
    const SDL_Rect r  = badgeRect(rowRect, indexFromRight);
    const bool ok     = rectsEqual(screen, r, ref, SDL_Rect{0, 0, r.w, r.h});
    SDL_FreeSurface(ref);
    return ok;
}

bool surfaceContainsText(SDL_Surface* screen, const SDL_Rect& area, const std::string& expected, TTF_Font* font,
                         bool selected, uint32_t bgPacked) {
    TextView tv(font, false);
    tv.setText(expected);
    tv.setColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
    SDL_Surface* ref = SDL_CreateRGBSurfaceWithFormat(0, 400, TTF_FontHeight(font), 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_FillRect(ref, nullptr, bgPacked);
    UiCompositor comp;
    comp.setLayerMode(UiLayerMode::SurfaceOnly);
    comp.setScreen(ref);
    std::unique_ptr<PageContext> ctx = PageContext::create(comp);
    const UiSize sz                  = comp.beginLayout(*ctx).layoutChild(tv, SDL_Rect{0, 0, 400, ref->h}).getSize();
    comp.drawFrame();

    bool found = false;
    for (int y = area.y; y <= area.y + area.h - sz.h && !found; y++) {
        for (int x = area.x; x <= area.x + area.w - sz.w && !found; x++) {
            if (rectsEqual(screen, SDL_Rect{x, y, sz.w, sz.h}, ref, SDL_Rect{0, 0, sz.w, sz.h})) found = true;
        }
    }
    SDL_FreeSurface(ref);
    return found;
}

}  // namespace

TEST(badge_icons_load_distinct_bitmaps) {
    const uint32_t bg  = Theme_getPackedColor(THEME_ROLE_PAGE_BACKGROUND, false);
    SDL_Surface* sComp = renderIconOnBg(ICON_COMPLETE, bg);
    SDL_Surface* sDown = renderIconOnBg(ICON_DOWNLOAD, bg);
    SDL_Surface* sProg = renderIconOnBg(ICON_WAITING, bg);
    SDL_Surface* sPlay = renderIconOnBg(ICON_PLAY, bg);

    const SDL_Rect r = {0, 0, SCALE1(14), SCALE1(14)};
    CHECK(!rectsEqual(sComp, r, sDown, r));
    CHECK(!rectsEqual(sComp, r, sProg, r));
    CHECK(!rectsEqual(sComp, r, sPlay, r));
    CHECK(!rectsEqual(sDown, r, sProg, r));
    CHECK(!rectsEqual(sDown, r, sPlay, r));
    CHECK(!rectsEqual(sProg, r, sPlay, r));

    SDL_FreeSurface(sComp);
    SDL_FreeSurface(sDown);
    SDL_FreeSurface(sProg);
    SDL_FreeSurface(sPlay);
}

TEST(download_state_badges_and_mid_transfer_precedence) {
    fake.reset();
    fake.addEpisode("g0", "Not Downloaded", 1800, 0, 0, false, false, -1);
    fake.addEpisode("g1", "Queued", 1800, 0, 0, false, false, PODCAST_DOWNLOAD_PENDING);
    // Partial file on disk during curl transfer must still show ICON_WAITING
    fake.addEpisode("g2", "Downloading With File", 1800, 0, 0, false, true, PODCAST_DOWNLOAD_DOWNLOADING, 45);
    fake.addEpisode("g3", "Downloaded Ready", 1800, 0, 0, false, true, -1);

    PageFixture f;
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_DOWNLOAD, true));
    CHECK(badgeMatches(f.screen, episodeRowRect(1), 0, ICON_WAITING, false));
    CHECK(badgeMatches(f.screen, episodeRowRect(2), 0, ICON_WAITING, false));
    CHECK(badgeMatches(f.screen, episodeRowRect(3), 0, ICON_PLAY, false));
}

TEST(played_badges_and_subtitles) {
    fake.reset();
    const uint32_t twoDaysAgo = static_cast<uint32_t>(std::time(nullptr)) - 2 * 24 * 3600;
    // Row 0: duration + date + played (selected)
    fake.addEpisode("g0", "Ep 0", 1930, twoDaysAgo, -1, false, true, -1);
    // Row 1: duration only + played
    fake.addEpisode("g1", "Ep 1", 1930, 0, -1, false, false, -1);
    // Row 2: date only + played
    fake.addEpisode("g2", "Ep 2", 0, twoDaysAgo, -1, false, false, PODCAST_DOWNLOAD_PENDING);
    // Row 3: no duration, no date + played
    fake.addEpisode("g3", "Ep 3", 0, 0, -1, false, true, -1);

    PageFixture f;
    const uint32_t selBg  = Theme_getPackedColor(THEME_ROLE_PAGE_BACKGROUND, true);
    const uint32_t pageBg = Theme_getPackedColor(THEME_ROLE_PAGE_BACKGROUND, false);

    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_PLAY, true));
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 1, ICON_COMPLETE, true));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(0), "32:10 | 2 days ago | Played", Fonts_getSmall(), true,
                              selBg));

    CHECK(badgeMatches(f.screen, episodeRowRect(1), 0, ICON_DOWNLOAD, false));
    CHECK(badgeMatches(f.screen, episodeRowRect(1), 1, ICON_COMPLETE, false));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(1), "32:10 | Played", Fonts_getSmall(), false, pageBg));

    CHECK(badgeMatches(f.screen, episodeRowRect(2), 0, ICON_WAITING, false));
    CHECK(badgeMatches(f.screen, episodeRowRect(2), 1, ICON_COMPLETE, false));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(2), "Queued", Fonts_getSmall(), false, pageBg));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(2), " | Played", Fonts_getSmall(), false, pageBg));

    CHECK(badgeMatches(f.screen, episodeRowRect(3), 0, ICON_PLAY, false));
    CHECK(badgeMatches(f.screen, episodeRowRect(3), 1, ICON_COMPLETE, false));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(3), "Played", Fonts_getSmall(), false, pageBg));
}

TEST(played_downloading_and_long_subtitle_preserve_played) {
    fake.reset();
    const uint32_t threeWeeksAgo = static_cast<uint32_t>(std::time(nullptr)) - 21 * 24 * 3600;
    // Row 0: Downloading + Played
    fake.addEpisode("g0", "Downloading Played", 1800, 0, -1, false, false, PODCAST_DOWNLOAD_DOWNLOADING, 60);
    // Row 1: New + long duration + date + Played (must preserve " | Played" on 640x480)
    fake.addEpisode("g1", "Long Subtitle", 4200, threeWeeksAgo, -1, true, true, -1);

    PageFixture f;
    const uint32_t selBg  = Theme_getPackedColor(THEME_ROLE_PAGE_BACKGROUND, true);
    const uint32_t pageBg = Theme_getPackedColor(THEME_ROLE_PAGE_BACKGROUND, false);

    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_WAITING, true));
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 1, ICON_COMPLETE, true));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(0), "Played", Fonts_getSmall(), true, selBg));

    CHECK(badgeMatches(f.screen, episodeRowRect(1), 0, ICON_PLAY, false));
    CHECK(badgeMatches(f.screen, episodeRowRect(1), 1, ICON_COMPLETE, false));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(1), " | Played", Fonts_getSmall(), false, pageBg));
}

TEST(x_toggles_played_badge_and_subtitle) {
    fake.reset();
    fake.addEpisode("g0", "Toggle Ep", 1930, 0, -1, false, true, -1);

    PageFixture f;
    const uint32_t selBg = Theme_getPackedColor(THEME_ROLE_PAGE_BACKGROUND, true);
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 1, ICON_COMPLETE, true));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(0), "32:10 | Played", Fonts_getSmall(), true, selBg));

    // Mark unplayed with X
    f.tap(input::Button::X);
    CHECK_EQ_INT(fake.episodes[0].ep.progress_sec, 0);
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_PLAY, true));
    CHECK(!badgeMatches(f.screen, episodeRowRect(0), 1, ICON_COMPLETE, true));
    CHECK(!surfaceContainsText(f.screen, episodeRowRect(0), "Played", Fonts_getSmall(), true, selBg));

    // Mark played again with X
    f.tap(input::Button::X);
    CHECK_EQ_INT(fake.episodes[0].ep.progress_sec, -1);
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_PLAY, true));
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 1, ICON_COMPLETE, true));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(0), "32:10 | Played", Fonts_getSmall(), true, selBg));
}

TEST(poll_refreshes_on_download_complete_and_fail_including_before_first_tick) {
    fake.reset();
    fake.addEpisode("g0", "Completes Before First Tick", 1800, 0, 0, false, false, PODCAST_DOWNLOAD_DOWNLOADING, 90);
    fake.addEpisode("g1", "Fails After Poll", 1800, 0, 0, false, false, PODCAST_DOWNLOAD_DOWNLOADING, 50);
    fake.addEpisode("g2", "Resumes After Complete", 1800, 0, 120, false, false, PODCAST_DOWNLOAD_DOWNLOADING, 50);

    PageFixture f;
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_WAITING, true));
    CHECK(badgeMatches(f.screen, episodeRowRect(1), 0, ICON_WAITING, false));
    CHECK(rightHintFor("A") == "CANCEL");

    // Complete g0 before the first 250 ms timer tick
    fake.episodes[0].dlState    = -1;
    fake.episodes[0].fileExists = true;
    f.waitMs(260);
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_PLAY, true));
    CHECK(rightHintFor("A") == "PLAY");

    // Move to g1, verify CANCEL hint, then fail its download after a poll
    f.tap(input::Button::DpadDown);
    CHECK(rightHintFor("A") == "CANCEL");
    fake.episodes[1].dlState    = -1;
    fake.episodes[1].fileExists = false;
    f.waitMs(260);
    CHECK(badgeMatches(f.screen, episodeRowRect(1), 0, ICON_DOWNLOAD, false));
    CHECK(rightHintFor("A") == "DOWNLOAD");

    // Move to g2 (has saved progress) and complete its download
    f.tap(input::Button::DpadDown);
    CHECK(rightHintFor("A") == "CANCEL");
    fake.episodes[2].dlState    = -1;
    fake.episodes[2].fileExists = true;
    f.waitMs(260);
    CHECK(badgeMatches(f.screen, episodeRowRect(2), 0, ICON_PLAY, true));
    CHECK(rightHintFor("A") == "RESUME");
}

TEST(cancel_refreshes_row_after_the_partial_file_is_removed) {
    fake.reset();
    fake.addEpisode("g0", "Cancelled", 1800, 0, 0, false, true, PODCAST_DOWNLOAD_DOWNLOADING, 40);

    PageFixture f;
    CHECK(rightHintFor("A") == "CANCEL");
    f.tap(input::Button::A);
    // The queue entry is gone but the partial file stays for a while
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_PLAY, true));
    // Cleanup takes longer than five seconds
    f.waitMs(7000);
    fake.episodes[0].fileExists = false;
    f.waitMs(260);
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_DOWNLOAD, true));
    CHECK(rightHintFor("A") == "DOWNLOAD");
}

TEST(each_cancel_refreshes_its_row_after_its_partial_file_is_removed) {
    fake.reset();
    fake.addEpisode("g0", "First", 1800, 0, 0, false, true, PODCAST_DOWNLOAD_DOWNLOADING, 40);
    fake.addEpisode("g1", "Second", 1800, 0, 0, false, true, PODCAST_DOWNLOAD_DOWNLOADING, 10);

    PageFixture f;
    f.tap(input::Button::A);
    f.tap(input::Button::DpadDown);
    f.tap(input::Button::A);
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_PLAY, false));
    CHECK(badgeMatches(f.screen, episodeRowRect(1), 0, ICON_PLAY, true));
    // The partial file of the second cancel goes first
    fake.episodes[1].fileExists = false;
    f.waitMs(260);
    CHECK(badgeMatches(f.screen, episodeRowRect(1), 0, ICON_DOWNLOAD, true));
    f.waitMs(1000);
    fake.episodes[0].fileExists = false;
    f.waitMs(260);
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 0, ICON_DOWNLOAD, false));
}

TEST(poll_refreshes_scrolled_into_view_download_and_background_playback_completion) {
    fake.reset();
    for (int i = 0; i < 8; i++) {
        char guid[16];
        char title[32];
        std::snprintf(guid, sizeof(guid), "g%d", i);
        std::snprintf(title, sizeof(title), "Ep %d", i);
        fake.addEpisode(guid, title, 1800, 0, 0, false, i != 7, i == 7 ? PODCAST_DOWNLOAD_DOWNLOADING : -1, 50);
    }
    fake.active = true;

    PageFixture f;
    // Background playback finishes before first 250 ms poll
    fake.active                      = false;
    fake.episodes[0].ep.progress_sec = -1;
    f.waitMs(260);
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 1, ICON_COMPLETE, true));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(0), "30:00 | Played", Fonts_getSmall(), true,
                              Theme_getPackedColor(THEME_ROLE_PAGE_BACKGROUND, true)));

    // Scroll down to Ep 7 (downloading), then complete it before next 250 ms poll
    for (int i = 0; i < 7; i++) f.tap(input::Button::DpadDown);
    fake.episodes[7].dlState    = -1;
    fake.episodes[7].fileExists = true;
    f.waitMs(260);
    // Summary scrolled off-screen, so visible episode rows start at listTop
    const int listTop = SCALE1(PADDING + PILL_SIZE);
    const int rowH    = SCALE1(PILL_SIZE) * 3 / 2;
    bool foundPlay    = false;
    for (int r = 0; r < 6; r++) {
        const SDL_Rect row = {SCALE1(PADDING), listTop + r * rowH, kScreenW - 2 * SCALE1(PADDING), rowH};
        if (badgeMatches(f.screen, row, 0, ICON_PLAY, true)) foundPlay = true;
    }
    CHECK(foundPlay);
}

TEST(poll_refreshes_when_the_episode_becomes_played_after_the_stop) {
    fake.reset();
    fake.addEpisode("g0", "Finishes", 1800, 0, 600, false, true);
    fake.active = true;

    PageFixture f;
    // The playback stops, and the episode becomes played only after the next poll
    fake.active = false;
    f.waitMs(260);
    fake.episodes[0].ep.progress_sec = -1;
    f.waitMs(260);
    CHECK(badgeMatches(f.screen, episodeRowRect(0), 1, ICON_COMPLETE, true));
    CHECK(surfaceContainsText(f.screen, episodeRowRect(0), "30:00 | Played", Fonts_getSmall(), true,
                              Theme_getPackedColor(THEME_ROLE_PAGE_BACKGROUND, true)));
}

TEST(idle_poll_reads_no_episode) {
    fake.reset();
    for (int i = 0; i < 8; i++) {
        char guid[16];
        std::snprintf(guid, sizeof(guid), "g%d", i);
        fake.addEpisode(guid, "Idle", 1800, 0, 0, false, i % 2 == 0);
    }

    PageFixture f;
    f.waitMs(300);
    fake.getEpisodeCalls = 0;
    f.waitMs(1000);
    CHECK(fake.getEpisodeCalls == 0);
}

int main() {
    SDL_Init(0);
    if (TTF_Init() != 0) {
        printf("SKIP no TTF: %s\n", TTF_GetError());
        return 0;
    }
    CFG_setFontFile(nullptr);
    Fonts_load();
    if (!Fonts_getLarge()) {
        printf("SKIP no font\n");
        return 0;
    }
    if (chdir("..") != 0) {
        printf("FAIL chdir ..\n");
        return 1;
    }
    Icons_init();
    if (chdir("test") != 0) {
        printf("FAIL chdir test\n");
        return 1;
    }
    if (!Icons_isLoaded()) {
        printf("SKIP no icons\n");
        return 0;
    }
    SDL_Surface* themeScreen = SDL_CreateRGBSurfaceWithFormat(0, 1, 1, 32, SDL_PIXELFORMAT_ARGB8888);
    Theme_init(themeScreen);

    RUN(badge_icons_load_distinct_bitmaps);
    RUN(download_state_badges_and_mid_transfer_precedence);
    RUN(played_badges_and_subtitles);
    RUN(played_downloading_and_long_subtitle_preserve_played);
    RUN(x_toggles_played_badge_and_subtitle);
    RUN(poll_refreshes_on_download_complete_and_fail_including_before_first_tick);
    RUN(cancel_refreshes_row_after_the_partial_file_is_removed);
    RUN(each_cancel_refreshes_its_row_after_its_partial_file_is_removed);
    RUN(poll_refreshes_scrolled_into_view_download_and_background_playback_completion);
    RUN(poll_refreshes_when_the_episode_becomes_played_after_the_stop);
    RUN(idle_poll_reads_no_episode);

    Icons_quit();
    SDL_FreeSurface(themeScreen);
    return test_summary();
}
