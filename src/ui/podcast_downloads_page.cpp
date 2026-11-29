#include "ui/podcast_downloads_page.hpp"

#include <cstdio>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "podcast.h"
#include "toast.h"
#include "ui/page/list_screen_controller.hpp"
#include "ui/page/screen_page.hpp"
#include "ui/view/empty_state_view.hpp"
#include "ui/view/list_adapter.hpp"
#include "ui/view/list_screen_view.hpp"
#include "ui/view/progress_bar_view.hpp"
#include "ui/view/rich_list_row_view.hpp"
#include "ui/view/text_view.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

using namespace input;

namespace {

constexpr const char* kLeftHints[]       = {"START", "CONTROLS", nullptr};
constexpr const char* kRightHints[]      = {"X", "REMOVE", "B", "BACK", nullptr};
constexpr const char* kEmptyRightHints[] = {"B", "BACK", nullptr};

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

/** Inline progress bar and speed/ETA text for an active download row. */
class DownloadSubtitleView final : public UiView {
public:
    DownloadSubtitleView() : infoText(Fonts_getSmall(), true) {
        infoText.setColor(Theme_getColor(THEME_ROLE_SECONDARY, false));
    }

    void update(int percent, const std::string& info, bool selected) {
        track.setPercent(percent);
        track.setSelected(selected);
        infoText.setText(info);
        infoText.setColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
    }

    void layout(UiLayoutContext& context) override {
        const UiSize max = context.getMaxSize();
        const int barW   = SCALE1(50);
        const int barH   = SCALE1(4);
        const int gap    = SCALE1(6);
        const int textH  = TTF_FontHeight(Fonts_getSmall());
        const int h      = std::max(barH, textH);
        context.setSize(UiSize{max.w, h});
        context.layoutChild(track, SDL_Rect{0, (h - barH) / 2, barW, barH});
        context.layoutChild(infoText, SDL_Rect{barW + gap, 0, std::max(0, max.w - barW - gap), textH});
    }

private:
    ProgressTrackView track;
    TextView infoText;
};

void updateDownloadRow(RichListRowView& row, const PodcastDownloadItem& item,
                       const PodcastDownloadProgress* progress, bool selected) {
    row.setTitle(item.episode_title);
    if (item.status == PODCAST_DOWNLOAD_DOWNLOADING) {
        char speed[32];
        char eta[32];
        char info[96];
        formatSpeed(speed, sizeof(speed), progress->speed_bps);
        formatEta(eta, sizeof(eta), progress->eta_sec);
        if (eta[0]) {
            std::snprintf(info, sizeof(info), "%d%%  %s  ETA %s", item.progress_percent, speed, eta);
        } else {
            std::snprintf(info, sizeof(info), "%d%%  %s", item.progress_percent, speed);
        }
        auto sub = std::static_pointer_cast<DownloadSubtitleView>(row.getSubtitleView());
        if (!sub) {
            sub = std::make_shared<DownloadSubtitleView>();
            row.setSubtitleView(sub);
        }
        sub->update(item.progress_percent, info, selected);
        return;
    }

    row.setSubtitleView(nullptr);
    if (item.status == PODCAST_DOWNLOAD_PENDING) {
        row.setSubtitleColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
        row.setSubtitle("Queued");
    } else if (item.status == PODCAST_DOWNLOAD_FAILED) {
        row.setSubtitleColor(Theme_getColor(THEME_ROLE_STATUS_ERROR, selected));
        if (item.retry_count > 0) {
            char fail[64];
            std::snprintf(fail, sizeof(fail), "[Failed after %d retries]", item.retry_count);
            row.setSubtitle(fail);
        } else {
            row.setSubtitle("[Failed]");
        }
    } else if (item.status == PODCAST_DOWNLOAD_COMPLETE) {
        row.setSubtitleColor(Theme_getColor(THEME_ROLE_STATUS_SUCCESS, selected));
        row.setSubtitle("Complete");
    }
}

class DownloadQueueAdapter final : public ListAdapter {
public:
    int getCount() const override {
        int count = 0;
        Podcast_getDownloadQueue(&count);
        return count;
    }

    long getItemId(int index) const override {
        int count                    = 0;
        PodcastDownloadItem* items   = Podcast_getDownloadQueue(&count);
        const std::string key        = index >= 0 && index < count ? items[index].episode_guid : "";
        const auto [it, added]       = ids.try_emplace(key, static_cast<long>(ids.size() + 1));
        return it->second;
    }

    std::shared_ptr<ListItemView> getView(int index) override {
        int count                  = 0;
        PodcastDownloadItem* items = Podcast_getDownloadQueue(&count);
        auto row                   = std::make_shared<RichListRowView>(Fonts_getMedium(), Fonts_getSmall());
        if (index >= 0 && index < count) updateDownloadRow(*row, items[index], Podcast_getDownloadProgress(), false);
        return row;
    }

private:
    mutable std::unordered_map<std::string, long> ids;
};

class PodcastDownloadsPageImpl final : public ScreenPageImpl<PodcastDownloadsPage, ListScreenView>,
                                       private ListScreenListener {
public:
    PodcastDownloadsPageImpl() : ScreenPageImpl("Downloads") {
        emptyState.setMessage("No downloads");
        getScreenView().setEmptyState(&emptyState);
    }

    std::span<const ButtonRequest> getButtonRequests() const override {
        return ListScreenController::getButtonRequests();
    }

    HelpId getHelpId() const override { return HELP_PODCAST_DOWNLOADS; }

    void onEnter() override {
        getScreenView().setAdapter(adapter);
        list.start();
        captureSnapshot();
        updateHeaderAndHints();
    }

    void onTick() override {
        Podcast_update();

        int count                            = 0;
        PodcastDownloadItem* items           = Podcast_getDownloadQueue(&count);
        const PodcastDownloadProgress* prog  = Podcast_getDownloadProgress();
        bool structureChanged                = (count != lastCount);
        bool dataChanged                     = (prog->speed_bps != lastSpeedBps || prog->eta_sec != lastEtaSec);
        if (!structureChanged) {
            for (int i = 0; i < count; i++) {
                if (lastGuids[static_cast<size_t>(i)] != items[i].episode_guid) {
                    structureChanged = true;
                    break;
                }
                if (items[i].status != lastStatuses[static_cast<size_t>(i)] ||
                    items[i].progress_percent != lastProgress[static_cast<size_t>(i)]) {
                    dataChanged = true;
                }
            }
        }
        if (structureChanged) {
            reloadQueue();
        } else if (dataChanged) {
            syncRows();
            captureSnapshot();
            updateHeaderAndHints();
        }
    }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (list.onButtonEvent(event)) return true;
        if (event.isSingleButton(Button::X)) {
            removeSelected();
            return true;
        }
        if (event.isSingleButton(Button::B)) {
            close();
            return true;
        }
        return false;
    }

private:
    void onSelectionChanged(int sel) override {
        int count                  = 0;
        PodcastDownloadItem* items = Podcast_getDownloadQueue(&count);
        cursorGuid                 = (sel >= 0 && sel < count) ? items[sel].episode_guid : "";
        syncRows();
    }

    void captureSnapshot() {
        int count                           = 0;
        PodcastDownloadItem* items          = Podcast_getDownloadQueue(&count);
        const PodcastDownloadProgress* prog = Podcast_getDownloadProgress();
        lastCount                           = count;
        lastSpeedBps                        = prog->speed_bps;
        lastEtaSec                          = prog->eta_sec;
        lastGuids.clear();
        lastStatuses.clear();
        lastProgress.clear();
        for (int i = 0; i < count; i++) {
            lastGuids.emplace_back(items[i].episode_guid);
            lastStatuses.push_back(items[i].status);
            lastProgress.push_back(items[i].progress_percent);
        }
        const int sel = list.getSelectedIndex();
        cursorGuid    = (sel >= 0 && sel < count) ? items[sel].episode_guid : "";
    }

    void reloadQueue() {
        int count                  = 0;
        PodcastDownloadItem* items = Podcast_getDownloadQueue(&count);
        const int oldSel           = list.getSelectedIndex();
        list.notifyDataChanged();
        if (!cursorGuid.empty()) {
            for (int i = 0; i < count; i++) {
                if (cursorGuid == items[i].episode_guid) {
                    if (i != list.getSelectedIndex()) list.setSelectedIndex(i);
                    break;
                }
            }
        } else if (oldSel >= 0 && count > 0) {
            list.setSelectedIndex(std::min(oldSel, count - 1));
        }
        syncRows();
        captureSnapshot();
        updateHeaderAndHints();
    }

    void syncRows() {
        int count                             = 0;
        PodcastDownloadItem* items            = Podcast_getDownloadQueue(&count);
        const PodcastDownloadProgress* prog   = Podcast_getDownloadProgress();
        const int sel                         = list.getSelectedIndex();
        for (int i = 0; i < count && i < list.getItemCount(); i++) {
            auto& row = static_cast<RichListRowView&>(list.getItemView(i));
            updateDownloadRow(row, items[i], prog, i == sel);
        }
    }

    void updateHeaderAndHints() {
        int count = 0;
        Podcast_getDownloadQueue(&count);
        if (count > 0) {
            const PodcastDownloadProgress* progress = Podcast_getDownloadProgress();
            char title[64];
            std::snprintf(title, sizeof(title), "Downloads (%d/%d)", progress->completed_count, progress->total_items);
            getScreenView().getTitleView().setText(title);
            getScreenView().getButtonHintsView().setHints(kLeftHints, kRightHints);
        } else {
            getScreenView().getTitleView().setText("Downloads");
            getScreenView().getButtonHintsView().setHints(kLeftHints, kEmptyRightHints);
        }
    }

    void removeSelected() {
        int count                  = 0;
        PodcastDownloadItem* items = Podcast_getDownloadQueue(&count);
        const int sel              = list.getSelectedIndex();
        if (sel < 0 || sel >= count) return;
        if (Podcast_cancelEpisodeDownload(items[sel].feed_url, items[sel].episode_guid) == 0) {
            Toast_show("Download removed", TOAST_DURATION);
            cursorGuid.clear();
        } else {
            Toast_show("Remove failed", TOAST_DURATION);
        }
        reloadQueue();
    }

    DownloadQueueAdapter adapter;
    EmptyStateView emptyState;
    ListScreenController list{getScreenView(), getScheduler(), *this};
    int lastCount    = -1;
    int lastSpeedBps = 0;
    int lastEtaSec   = 0;
    std::string cursorGuid;
    std::vector<std::string> lastGuids;
    std::vector<PodcastDownloadStatus> lastStatuses;
    std::vector<int> lastProgress;
};

}  // namespace

std::unique_ptr<UiPageImplBase> PodcastDownloadsPage::createPageImpl() const {
    return std::make_unique<PodcastDownloadsPageImpl>();
}
