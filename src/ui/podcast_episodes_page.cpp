#include "ui/podcast_episodes_page.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <memory>
#include <string>
#include <unordered_map>

#include "podcast.h"
#include "podcast_session.h"
#include "toast.h"
#include "ui/page/list_page_controller.hpp"
#include "ui/page/screen_page.hpp"
#include "ui/podcast_playing_page.hpp"
#include "ui/view/list_adapter.hpp"
#include "ui/view/list_item_view.hpp"
#include "ui/view/list_screen_view.hpp"
#include "ui/view/multiline_text_view.hpp"
#include "ui/view/progress_bar_view.hpp"
#include "ui/view/rich_list_row_view.hpp"
#include "ui/view/spanned_text.hpp"
#include "ui/view/text_view.hpp"
#include "ui/wifi_dialog_page.hpp"
#include "ui_fonts.h"
#include "ui_icons.h"
#include "ui_podcast.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

using namespace input;

namespace {

constexpr int kTypeSummary   = 0;
constexpr int kTypeEpisode   = 1;
constexpr int kTypeEmptyNote = 2;

// Upper bound, in polls of 250 ms, of the refresh after a cancel while the partial file stays
constexpr int kCancelRefreshTicks = 240;

constexpr int kSummaryPadY      = 2;
constexpr int kSummaryArtGapX   = 8;
constexpr int kSummaryTitleGap  = 1;
constexpr int kSummaryAuthorGap = 2;
constexpr int kSummaryDescLines = 3;

constexpr const char* kLeftHints[]            = {"START", "CONTROLS", nullptr};
constexpr const char* kEmptyRightHints[]      = {"B", "BACK", nullptr};
constexpr const char* kCancelRightHints[]     = {"B", "BACK", "A", "CANCEL", "Y", "REFRESH", nullptr};
constexpr const char* kPlayRightHints[]       = {"B", "BACK", "A", "PLAY", "Y", "REFRESH", nullptr};
constexpr const char* kResumeRightHints[]     = {"B", "BACK", "A", "RESUME", "Y", "REFRESH", nullptr};
constexpr const char* kDownloadRightHints[]   = {"B", "BACK", "A", "DOWNLOAD", "Y", "REFRESH", nullptr};

int summaryTextBlockHeight() {
    return TTF_FontHeight(Fonts_getMedium()) + SCALE1(kSummaryTitleGap) + TTF_FontHeight(Fonts_getSmall()) +
           SCALE1(kSummaryAuthorGap) + kSummaryDescLines * TTF_FontHeight(Fonts_getTiny());
}

std::string firstLineOnly(const char* text) {
    if (!text) return {};
    std::string result;
    for (const char* p = text; *p && *p != '\n' && *p != '\r'; p++) result.push_back(*p);
    return result;
}

void formatDurationPair(char* buf, size_t size, int progressSec, int durationSec) {
    char pBuf[16];
    char dBuf[16];
    Podcast_formatDuration(pBuf, progressSec > 0 ? progressSec : 0);
    Podcast_formatDuration(dBuf, durationSec);
    std::snprintf(buf, size, "%s/%s", pBuf, dBuf);
}

void formatDate(char* buf, size_t size, uint32_t timestamp) {
    if (timestamp == 0) {
        buf[0] = '\0';
        return;
    }
    const time_t now = std::time(nullptr);
    const time_t pub = static_cast<time_t>(timestamp);
    const int days   = static_cast<int>((now - pub) / (24 * 3600));
    if (days == 0) {
        std::snprintf(buf, size, "Today");
    } else if (days == 1) {
        std::snprintf(buf, size, "Yesterday");
    } else if (days < 7) {
        std::snprintf(buf, size, "%d days ago", days);
    } else if (days < 30) {
        std::snprintf(buf, size, "%d weeks ago", days / 7);
    } else {
        const struct tm* tm = std::localtime(&pub);
        std::strftime(buf, size, "%b %d", tm);
    }
}

/** Non-selectable feed header showing artwork, title, author, and up to 3 description lines. */
class PodcastSummaryView final : public ListItemView {
public:
    PodcastSummaryView()
        : titleView(Fonts_getMedium(), true), authorView(Fonts_getSmall(), true), descView(Fonts_getTiny()) {
        titleView.setColor(Theme_getColor(THEME_ROLE_PRIMARY, false));
        authorView.setColor(Theme_getColor(THEME_ROLE_SECONDARY, false));
        descView.setLineHeight(TTF_FontHeight(Fonts_getTiny()));
        descView.setMaxLines(kSummaryDescLines);
    }

    void update(const PodcastFeed* feed) {
        if (!feed) {
            art = nullptr;
            titleView.setText("");
            authorView.setText("");
            descView.setText("");
            hasAuthor = false;
            hasDesc   = false;
            return;
        }
        SDL_Surface* newArt = Podcast_getEpisodeHeaderArt(feed->feed_id, summaryTextBlockHeight());
        if (newArt != art) {
            art   = newArt;
            dirty = true;
        }
        titleView.setText(feed->title);
        hasAuthor = feed->author[0] != '\0';
        authorView.setText(feed->author);
        const std::string line = firstLineOnly(feed->description);
        hasDesc                = !line.empty();
        if (hasDesc) {
            SpannedText span;
            span.add(line, {.role = THEME_ROLE_SECONDARY});
            descView.setText(span);
        } else {
            descView.setText("");
        }
    }

    void setSelected(bool) override {}

    void layout(UiLayoutContext& context) override {
        const int maxW     = context.getMaxSize().w;
        const int padY     = SCALE1(kSummaryPadY);
        const int artSize  = art ? art->w : 0;
        const int textX    = art ? artSize + SCALE1(kSummaryArtGapX) : 0;
        const int textMaxW = std::max(0, maxW - textX);

        UiLayoutContext measuring = context.createMeasuringContext();
        const int titleH          = TTF_FontHeight(Fonts_getMedium());
        const int authorH         = hasAuthor ? TTF_FontHeight(Fonts_getSmall()) : 0;
        int descH                 = 0;
        if (hasDesc) {
            descH = measuring.layoutChild(descView, SDL_Rect{0, 0, textMaxW, SCALE1(400)}).getSize().h;
        }

        int textH = titleH + SCALE1(kSummaryTitleGap);
        if (hasAuthor) textH += authorH + SCALE1(kSummaryAuthorGap);
        textH += descH;

        const int blockH = std::max(textH, artSize);
        const int totalH = blockH + 2 * padY;
        context.setSize(UiSize{maxW, totalH});

        artRect = {0, padY, artSize, artSize};
        int ty  = padY;
        context.layoutChild(titleView, SDL_Rect{textX, ty, textMaxW, titleH});
        ty += titleH + SCALE1(kSummaryTitleGap);
        if (hasAuthor) {
            context.layoutChild(authorView, SDL_Rect{textX, ty, textMaxW, authorH});
            ty += authorH + SCALE1(kSummaryAuthorGap);
        }
        if (hasDesc) {
            context.layoutChild(descView, SDL_Rect{textX, ty, textMaxW, descH});
        }
    }

    bool isDirty() const override { return dirty; }

    void draw(UiDrawContext& context) override {
        dirty = false;
        if (!art || artRect.w <= 0 || artRect.h <= 0) return;
        context.setContentRect(artRect);
        SDL_Rect dst = artRect;
        SDL_BlitScaled(art, nullptr, context.getSurface(), &dst);
    }

private:
    TextView titleView;
    TextView authorView;
    MultilineTextView descView;
    SDL_Surface* art = nullptr;
    SDL_Rect artRect{};
    bool hasAuthor = false;
    bool hasDesc   = false;
    bool dirty     = true;
};

/** Non-selectable centered message shown under the summary when a feed has no episodes. */
class EmptyEpisodeNoteView final : public ListItemView {
public:
    EmptyEpisodeNoteView() : text(Fonts_getMedium(), true) {
        text.setText("No episodes available");
        text.setColor(Theme_getColor(THEME_ROLE_PRIMARY, false));
    }

    void setSelected(bool) override {}

    void layout(UiLayoutContext& context) override {
        const UiSize max = context.getMaxSize();
        const int h      = std::max(TTF_FontHeight(Fonts_getMedium()) + SCALE1(16), SCALE1(48));
        const UiSize ts  = context.createMeasuringContext().layoutChild(text, SDL_Rect{0, 0, max.w, h}).getSize();
        context.setSize(UiSize{max.w, h});
        context.layoutChild(text, SDL_Rect{(max.w - ts.w) / 2, (h - ts.h) / 2, ts.w, ts.h});
    }

private:
    TextView text;
};

/** Right-side icon badges for an episode row (played and download state). */
class EpisodeBadgesView final : public UiView {
public:
    void setBadges(bool showPlayed, IconId status) {
        played = showPlayed;
        statusIcon.setIcon(status);
        const SDL_Color color = Theme_getColor(THEME_ROLE_PRIMARY, false);
        playedIcon.setColor(color);
        statusIcon.setColor(color);
    }

    void layout(UiLayoutContext& context) override {
        const int iconSize = SCALE1(14);
        const int gap      = SCALE1(2);
        const int count    = played ? 2 : 1;
        const int totalW   = count * iconSize + (count - 1) * gap;
        context.setSize(UiSize{totalW, iconSize});
        int x = 0;
        if (played) {
            context.layoutChild(playedIcon, SDL_Rect{x, 0, iconSize, iconSize});
            x += iconSize + gap;
        }
        context.layoutChild(statusIcon, SDL_Rect{x, 0, iconSize, iconSize});
    }

private:
    IconView playedIcon{ICON_COMPLETE};
    IconView statusIcon{ICON_DOWNLOAD};
    bool played = false;
};

/** Subtitle view showing an optional "New" tag, progress bar or metadata, and optional "Played" suffix. */
class EpisodeSubtitleView final : public UiView {
public:
    EpisodeSubtitleView()
        : newTag(Fonts_getTiny(), false), statusText(Fonts_getSmall(), true), playedText(Fonts_getSmall(), false) {
        newTag.setText("New");
    }

    void configure(bool isNew, bool downloading, int progress, const std::string& text, bool isPlayed, bool selected) {
        showNew         = isNew;
        showProgressBar = downloading;
        showPlayed      = isPlayed;
        hasStatusText   = !text.empty();
        newTag.setColor(Theme_getColor(THEME_ROLE_PRIMARY, selected));
        track.setPercent(progress);
        track.setSelected(selected);
        const SDL_Color secondary = Theme_getColor(THEME_ROLE_SECONDARY, selected);
        statusText.setText(text);
        statusText.setColor(secondary);
        playedText.setText(showPlayed ? ((!showProgressBar && hasStatusText) ? " | Played" : "Played") : "");
        playedText.setColor(secondary);
    }

    void layout(UiLayoutContext& context) override {
        const UiSize max       = context.getMaxSize();
        const int smallH       = TTF_FontHeight(Fonts_getSmall());
        UiLayoutContext measure = context.createMeasuringContext();
        int x                  = 0;
        if (showNew) {
            const UiSize newSize = measure.layoutChild(newTag, SDL_Rect{0, 0, max.w, smallH}).getSize();
            context.layoutChild(newTag, SDL_Rect{x, (smallH - newSize.h) / 2, newSize.w, newSize.h});
            x += newSize.w + SCALE1(4);
        }
        const int playedW =
            showPlayed ? measure.layoutChild(playedText, SDL_Rect{0, 0, std::max(0, max.w - x), smallH}).getSize().w
                       : 0;
        if (showProgressBar) {
            const int playedGap = SCALE1(6);
            const int barAvail  = std::max(0, max.w - x - (showPlayed ? playedGap + playedW : 0));
            const int barW      = std::min(SCALE1(50), barAvail);
            // The track is beside words, thus it sits on the x-height and takes its thickness
            const int barH      = Fonts_getMetric(Fonts_getSmall(), FONT_METRIC_X_HEIGHT);
            const int barY      = Fonts_getMetric(Fonts_getSmall(), FONT_METRIC_ASCENT) - barH;
            context.layoutChild(track, SDL_Rect{x, barY, barW, barH});
            x += barW;
            if (showPlayed && max.w - x > playedGap) {
                x += playedGap;
                const int pw = std::min(playedW, max.w - x);
                context.layoutChild(playedText, SDL_Rect{x, 0, pw, smallH});
                x += pw;
            }
            context.setSize(UiSize{x, smallH});
            return;
        }
        if (hasStatusText) {
            const int statusAvail = std::max(0, max.w - x - playedW);
            const UiSize tSize =
                measure.layoutChild(statusText, SDL_Rect{0, 0, statusAvail, smallH}).getSize();
            context.layoutChild(statusText, SDL_Rect{x, 0, statusAvail, smallH});
            x += tSize.w;
        }
        if (showPlayed) {
            const int pw = std::min(playedW, std::max(0, max.w - x));
            context.layoutChild(playedText, SDL_Rect{x, 0, pw, smallH});
            x += pw;
        }
        context.setSize(UiSize{x, smallH});
    }

private:
    TextView newTag;
    ProgressTrackView track;
    TextView statusText;
    TextView playedText;
    bool showNew         = false;
    bool showProgressBar = false;
    bool showPlayed      = false;
    bool hasStatusText   = false;
};

bool syncEpisodeRow(RichListRowView& row, const PodcastFeed* feed, int feedIndex, int epIndex, bool selected) {
    PodcastEpisode* ep = Podcast_getEpisode(feedIndex, epIndex);
    if (!feed || !ep) return false;
    row.setTitle(ep->title);

    int dlProgress         = 0;
    const int dlState      = Podcast_getEpisodeDownloadStatus(feed->feed_url, ep->guid, &dlProgress);
    const bool inProgress  = (dlState == PODCAST_DOWNLOAD_PENDING || dlState == PODCAST_DOWNLOAD_DOWNLOADING);
    const bool downloaded  = !inProgress && Podcast_episodeFileExists(const_cast<PodcastFeed*>(feed), epIndex);
    const bool played      = (ep->progress_sec == -1);
    const IconId statusBadge = inProgress ? ICON_WAITING : (downloaded ? ICON_PLAY : ICON_DOWNLOAD);

    auto badges = std::static_pointer_cast<EpisodeBadgesView>(row.getRightView());
    if (!badges) {
        badges = std::make_shared<EpisodeBadgesView>();
        row.setRightView(badges);
    }
    badges->setBadges(played, statusBadge);

    std::string text;
    if (dlState == PODCAST_DOWNLOAD_PENDING) {
        text = "Queued";
    } else if (dlState != PODCAST_DOWNLOAD_DOWNLOADING) {
        char dur[64]  = "";
        char date[32] = "";
        if (ep->progress_sec > 0 && ep->duration_sec > 0) {
            formatDurationPair(dur, sizeof(dur), ep->progress_sec, ep->duration_sec);
        } else if (ep->duration_sec > 0) {
            Podcast_formatDuration(dur, ep->duration_sec);
        }
        formatDate(date, sizeof(date), ep->pub_date);
        if (dur[0] && date[0]) {
            char combined[96];
            std::snprintf(combined, sizeof(combined), "%s | %s", dur, date);
            text = combined;
        } else if (dur[0]) {
            text = dur;
        } else if (date[0]) {
            text = date;
        }
    }

    if (ep->is_new || dlState == PODCAST_DOWNLOAD_DOWNLOADING || played) {
        auto sub = std::static_pointer_cast<EpisodeSubtitleView>(row.getSubtitleView());
        if (!sub) {
            sub = std::make_shared<EpisodeSubtitleView>();
            row.setSubtitleView(sub);
        }
        sub->configure(ep->is_new, dlState == PODCAST_DOWNLOAD_DOWNLOADING, dlProgress, text, played, selected);
    } else {
        row.setSubtitleView(nullptr);
        row.setSubtitleColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
        row.setSubtitle(text);
    }
    return inProgress;
}

class EpisodesAdapter final : public ListAdapter {
public:
    explicit EpisodesAdapter(int feedIndex) : feedIndex(feedIndex) {}

    int getCount() const override {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        if (!feed) return 0;
        return 1 + (feed->episode_count > 0 ? feed->episode_count : 1);
    }

    bool isSelectable(int index) const override {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        if (!feed || feed->episode_count == 0) return false;
        return index >= 1;
    }

    int getItemType(int index) const override {
        if (index == 0) return kTypeSummary;
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        if (!feed || feed->episode_count == 0) return kTypeEmptyNote;
        return kTypeEpisode;
    }

    void invalidateIds() {
        cachedIds.clear();
        cachedEpisodeCount = -1;
    }

    long getItemId(int index) const override {
        if (index == 0) return 1;
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        if (!feed || feed->episode_count == 0) return 2;
        const int epIndex = index - 1;
        if (cachedEpisodeCount != feed->episode_count) {
            cachedIds.assign(static_cast<size_t>(feed->episode_count), 0);
            cachedEpisodeCount = feed->episode_count;
        }
        if (epIndex >= 0 && epIndex < cachedEpisodeCount && cachedIds[static_cast<size_t>(epIndex)] != 0) {
            return cachedIds[static_cast<size_t>(epIndex)];
        }
        PodcastEpisode* ep     = Podcast_getEpisode(feedIndex, epIndex);
        const std::string key  = ep ? ep->guid : std::to_string(index);
        const auto [it, added] = ids.try_emplace(key, static_cast<long>(ids.size() + 10));
        if (epIndex >= 0 && epIndex < cachedEpisodeCount) {
            cachedIds[static_cast<size_t>(epIndex)] = it->second;
        }
        return it->second;
    }

    std::shared_ptr<ListItemView> getView(int index) override {
        if (index == 0) {
            auto summary = std::make_shared<PodcastSummaryView>();
            summary->update(Podcast_getSubscription(feedIndex));
            return summary;
        }
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        if (!feed || feed->episode_count == 0) {
            return std::make_shared<EmptyEpisodeNoteView>();
        }
        auto row = std::make_shared<RichListRowView>(Fonts_getMedium(), Fonts_getSmall());
        syncEpisodeRow(*row, feed, feedIndex, index - 1, false);
        return row;
    }

private:
    int feedIndex;
    mutable std::unordered_map<std::string, long> ids;
    mutable std::vector<long> cachedIds;
    mutable int cachedEpisodeCount = -1;
};

std::string feedTitle(int feedIndex) {
    PodcastFeed* feed = Podcast_getSubscription(feedIndex);
    return feed ? feed->title : "Episodes";
}

class PodcastEpisodesPageImpl final : public ScreenPageImpl<PodcastEpisodesPage, ListScreenView>,
                                      private ListPageListener {
public:
    explicit PodcastEpisodesPageImpl(int feedIndex)
        : ScreenPageImpl(feedTitle(feedIndex)), feedIndex(feedIndex), adapter(feedIndex) {}

    std::span<const ButtonRequest> getButtonRequests() const override {
        return ListPageController::getButtonRequests();
    }

    HelpId getHelpId() const override { return HELP_PODCAST_EPISODES; }

    void onEnter() override {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        lastEpisodeCount  = feed ? feed->episode_count : -1;
        getScreenView().setAdapter(adapter);
        list.start();
        syncVisibleRows();
        updateHints();
        wasPlaying = PodcastSession_isActive();
        scheduleDownloadPoll();
    }

    void resume() override {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        const int epCount = feed ? feed->episode_count : -1;
        if (epCount != lastEpisodeCount) {
            adapter.invalidateIds();
            list.notifyDataChanged();
            lastEpisodeCount = epCount;
        }
        syncVisibleRows();
        updateHints();
        wasPlaying = PodcastSession_isActive();
    }

    void onTick() override {
        Podcast_update();

        if (Podcast_checkRefreshCompleted()) {
            PodcastFeed* feed = Podcast_getSubscription(feedIndex);
            Podcast_invalidateEpisodeCache();
            adapter.invalidateIds();
            lastEpisodeCount = feed ? feed->episode_count : -1;
            if (feed && feed->new_episode_count > 0) {
                char msg[64];
                std::snprintf(msg, sizeof(msg), "%d new episode%s found!", feed->new_episode_count,
                              feed->new_episode_count > 1 ? "s" : "");
                Toast_show(msg, TOAST_DURATION);
            } else {
                Toast_show("Already up to date", TOAST_DURATION);
            }
            Podcast_saveSubscriptions();
            if (feed) getScreenView().getTitleView().setText(feed->title);
            list.notifyDataChanged();
            syncVisibleRows();
            updateHints();
        }
        const int firstVis = list.getFirstVisibleIndex();
        const int lastVis  = list.getLastVisibleIndex();
        if (firstVis != lastSyncedFirst || lastVis != lastSyncedLast) {
            syncVisibleRows();
        }
    }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (list.onButtonEvent(event)) return true;
        if (event.isSingleButton(Button::A)) {
            activateSelected();
            return true;
        }
        if (event.isSingleButton(Button::X)) {
            togglePlayed();
            return true;
        }
        if (event.isSingleButton(Button::Y)) {
            refreshFeed();
            return true;
        }
        if (event.isSingleButton(Button::B)) {
            close();
            return true;
        }
        return false;
    }

private:
    void onSelectionChanged(int) override {
        syncVisibleRows();
        updateHints();
    }

    int selectedEpisodeIndex() const {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        const int sel     = list.getSelectedIndex();
        if (!feed || feed->episode_count == 0 || sel < 1) return -1;
        return sel - 1;
    }

    bool hasActiveEpisodeTransfer() const {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        if (!feed || feed->episode_count <= 0) return false;
        const int count    = list.getItemCount();
        const int firstVis = list.getFirstVisibleIndex();
        const int lastVis  = list.getLastVisibleIndex();
        const int start    = firstVis >= 0 ? std::max(1, firstVis) : 1;
        const int end      = lastVis >= 1 ? std::min(count - 1, lastVis) : std::min(count - 1, 8);
        auto isRowActive   = [&](int i) {
            if (i < 1 || i >= count || adapter.getItemType(i) != kTypeEpisode) return false;
            PodcastEpisode* ep = Podcast_getEpisode(feedIndex, i - 1);
            if (!ep) return false;
            const int dlState = Podcast_getEpisodeDownloadStatus(feed->feed_url, ep->guid, nullptr);
            return dlState == PODCAST_DOWNLOAD_PENDING || dlState == PODCAST_DOWNLOAD_DOWNLOADING;
        };
        for (int i = start; i <= end; i++) {
            if (isRowActive(i)) return true;
        }
        const int sel = list.getSelectedIndex();
        if (sel >= 1 && (sel < start || sel > end) && isRowActive(sel)) return true;
        return false;
    }

    // Returns true while the poll must refresh the rows after a cancel. The last refresh runs
    // after the worker removed the partial file.
    bool isCancelCleanupPending() {
        if (cancelRefreshTicks.empty()) return false;
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        std::erase_if(cancelRefreshTicks, [feed](auto& entry) {
            return !feed || --entry.second <= 0 || !Podcast_episodeFileExists(feed, entry.first);
        });
        return true;
    }

    void scheduleDownloadPoll() {
        getScheduler().postDelayed(
            [this] {
                const bool downloading = Podcast_isDownloading() && hasActiveEpisodeTransfer();
                const bool playing     = PodcastSession_isActive();
                const bool stopped     = wasPlaying && !playing;
                const bool cancelling  = isCancelCleanupPending();
                if (downloading || wasDownloading || cancelling || playing != wasPlaying || refreshAfterStop) {
                    syncVisibleRows();
                    updateHints();
                }
                // The episode can become played some frames after the playback stops
                refreshAfterStop = stopped;
                wasPlaying       = playing;
                scheduleDownloadPoll();
            },
            250);
    }

    void syncVisibleRows() {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        if (!feed) return;
        const int count = list.getItemCount();
        if (count > 0 && adapter.getItemType(0) == kTypeSummary) {
            static_cast<PodcastSummaryView&>(list.getItemView(0)).update(feed);
        }
        const int firstVis = list.getFirstVisibleIndex();
        const int lastVis  = list.getLastVisibleIndex();
        const int start    = firstVis >= 0 ? std::max(1, firstVis) : 1;
        // Before the first layout, ListView reports firstVisible = lastVisible = 0 (summary only)
        const int end           = lastVis >= 1 ? std::min(count - 1, lastVis) : std::min(count - 1, 8);
        const int sel           = list.getSelectedIndex();
        bool renderedInProgress = false;
        auto syncIndex          = [&](int i) {
            if (i >= 1 && i < count && adapter.getItemType(i) == kTypeEpisode) {
                if (syncEpisodeRow(static_cast<RichListRowView&>(list.getItemView(i)), feed, feedIndex, i - 1,
                                   i == sel)) {
                    renderedInProgress = true;
                }
            }
        };
        for (int i = start; i <= end; i++) syncIndex(i);
        // On scroll or page move, onSelectionChanged runs before layout updates the visible range
        if (sel >= 1 && (sel < start || sel > end)) syncIndex(sel);
        if (lastSyncedSelection >= 1 && lastSyncedSelection != sel &&
            (lastSyncedSelection < start || lastSyncedSelection > end)) {
            syncIndex(lastSyncedSelection);
        }
        wasDownloading      = renderedInProgress;
        lastSyncedSelection = sel;
        lastSyncedFirst     = firstVis;
        lastSyncedLast      = lastVis;
    }

    void updateHints() {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        const int epIdx   = selectedEpisodeIndex();
        if (!feed || epIdx < 0) {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kEmptyRightHints);
            return;
        }
        PodcastEpisode* ep = Podcast_getEpisode(feedIndex, epIdx);
        if (!ep) {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kEmptyRightHints);
            return;
        }
        int dlProgress    = 0;
        const int dlState = Podcast_getEpisodeDownloadStatus(feed->feed_url, ep->guid, &dlProgress);
        if (dlState == PODCAST_DOWNLOAD_DOWNLOADING || dlState == PODCAST_DOWNLOAD_PENDING) {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kCancelRightHints);
        } else if (Podcast_episodeFileExists(feed, epIdx)) {
            getScreenView().getButtonHintsView().setHints(
                kLeftHints, ep->progress_sec > 0 ? kResumeRightHints : kPlayRightHints);
        } else {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kDownloadRightHints);
        }
    }

    void activateSelected() {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        const int epIdx   = selectedEpisodeIndex();
        if (!feed || epIdx < 0) return;
        PodcastEpisode* ep = Podcast_getEpisode(feedIndex, epIdx);
        if (!ep) return;

        int dlProgress    = 0;
        const int dlState = Podcast_getEpisodeDownloadStatus(feed->feed_url, ep->guid, &dlProgress);
        if (dlState == PODCAST_DOWNLOAD_DOWNLOADING || dlState == PODCAST_DOWNLOAD_PENDING) {
            Toast_show(Podcast_cancelEpisodeDownload(feed->feed_url, ep->guid) == 0 ? "Download cancelled"
                                                                                    : "Cancel failed",
                       TOAST_DURATION);
            // The worker deletes the partial file after the queue entry is gone
            cancelRefreshTicks[epIdx] = kCancelRefreshTicks;
            syncVisibleRows();
            updateHints();
            return;
        }

        if (Podcast_episodeFileExists(feed, epIdx)) {
            // The start reads other pages of the episode cache, which hold `ep`
            const std::string guid  = ep->guid;
            const std::string title = ep->title;
            if (PodcastSession_start(feed->feed_url, guid.c_str()) != PODCAST_START_FAILED) {
                Podcast_clearNewFlag(feedIndex, epIdx);
                Podcast_updateContinueListening(feed->feed_url, feed->feed_id, guid.c_str(), title.c_str(),
                                                feed->title, feed->artwork_url);
                getNavigator().open(PodcastPlayingPage{});
            } else {
                Toast_show("Failed to play", TOAST_DURATION);
            }
            return;
        }

        getNavigator().openForResult(WifiDialogPage{}, [this, epIdx](const bool& connected) {
            if (!connected) return;
            PodcastFeed* curFeed = Podcast_getSubscription(feedIndex);
            if (curFeed && Podcast_queueDownload(curFeed, epIdx) == 0) {
                Toast_show("Downloading...", TOAST_DURATION);
            } else {
                Toast_show("Download failed", TOAST_DURATION);
            }
            syncVisibleRows();
            updateHints();
        });
    }

    void togglePlayed() {
        PodcastFeed* feed = Podcast_getSubscription(feedIndex);
        const int epIdx   = selectedEpisodeIndex();
        if (!feed || epIdx < 0) return;
        PodcastEpisode* ep = Podcast_getEpisode(feedIndex, epIdx);
        if (!ep) return;
        if (ep->progress_sec == -1) {
            ep->progress_sec = 0;
            Podcast_saveProgress(feed->feed_url, ep->guid, 0);
            Toast_show("Marked as unplayed", TOAST_DURATION);
        } else {
            ep->progress_sec = -1;
            Podcast_markAsPlayed(feed->feed_url, ep->guid);
            Podcast_removeContinueListening(feed->feed_url, ep->guid);
            Toast_show("Marked as played", TOAST_DURATION);
        }
        Podcast_flushProgress();
        syncVisibleRows();
        updateHints();
    }

    void refreshFeed() {
        if (!Podcast_getSubscription(feedIndex)) return;
        if (Podcast_isRefreshing()) {
            Toast_show("Already refreshing...", TOAST_DURATION);
            return;
        }
        getNavigator().openForResult(WifiDialogPage{}, [this](const bool& connected) {
            if (!connected) return;
            Podcast_startRefreshFeed(feedIndex);
            Toast_show("Checking for new episodes...", TOAST_DURATION);
        });
    }

    int feedIndex;
    EpisodesAdapter adapter;
    ListPageController list{getScreenView(), getScheduler(), *this};
    bool wasDownloading     = false;
    bool wasPlaying         = false;
    bool refreshAfterStop   = false;
    // Polls left, for each episode index with a cancel, until the refresh stops
    std::unordered_map<int, int> cancelRefreshTicks;
    int lastSyncedSelection = -1;
    int lastEpisodeCount    = -1;
    int lastSyncedFirst     = -1;
    int lastSyncedLast      = -1;
};

}  // namespace

std::unique_ptr<UiPageImplBase> PodcastEpisodesPage::createPageImpl() const {
    return std::make_unique<PodcastEpisodesPageImpl>(feedIndex);
}
