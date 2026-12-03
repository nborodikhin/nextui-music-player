#include "ui/podcast_downloads_page.hpp"

#include <cstdio>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "podcast.h"
#include "toast.h"
#include "ui/page/list_page_controller.hpp"
#include "ui/page/screen_page.hpp"
#include "ui/view/empty_state_view.hpp"
#include "ui/view/list_adapter.hpp"
#include "ui/view/list_screen_view.hpp"
#include "ui/view/download_progress_view.hpp"
#include "ui/view/rich_list_row_view.hpp"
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

void updateDownloadRow(RichListRowView& row, const PodcastDownloadItem& item,
                       const PodcastDownloadProgress* progress, bool selected) {
    row.setTitle(item.episode_title);
    if (item.status == PODCAST_DOWNLOAD_DOWNLOADING) {
        auto progressView = std::static_pointer_cast<DownloadProgressView>(row.getSubtitleView());
        if (!progressView) {
            progressView = std::make_shared<DownloadProgressView>();
            row.setSubtitleView(progressView);
        }
        progressView->setProgress(item.progress_percent, progress->speed_bps, progress->eta_sec);
        progressView->setSelected(selected);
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
                                       private ListPageListener {
public:
    PodcastDownloadsPageImpl() : ScreenPageImpl("Downloads") {
        emptyState.setMessage("No downloads");
        getScreenView().setEmptyState(&emptyState);
    }

    std::span<const ButtonRequest> getButtonRequests() const override {
        return ListPageController::getButtonRequests();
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
    ListPageController list{getScreenView(), getScheduler(), *this};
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
