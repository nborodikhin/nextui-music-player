#include "ui/downloader_queue_page.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "downloader.h"
#include "ui/page/list_page_controller.hpp"
#include "ui/page/screen_page.hpp"
#include "ui/view/download_progress_view.hpp"
#include "ui/view/empty_state_view.hpp"
#include "ui/view/list_adapter.hpp"
#include "ui/view/list_screen_view.hpp"
#include "ui/view/rich_list_row_view.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"

using namespace input;

namespace {

constexpr const char* kLeftHints[]       = {"START", "CONTROLS", nullptr};
constexpr const char* kRightHints[]      = {"X", "REMOVE", "B", "BACK", nullptr};
constexpr const char* kEmptyRightHints[] = {"B", "BACK", nullptr};

/** The progress of a download changes about once a second */
constexpr uint32_t kRefreshMs = 250;

void updateQueueRow(RichListRowView& row, const DownloaderQueueItem& item, bool selected) {
    row.setTitle(item.title);
    if (item.status == DOWNLOADER_STATUS_DOWNLOADING) {
        auto progressView = std::static_pointer_cast<DownloadProgressView>(row.getSubtitleView());
        if (!progressView) {
            progressView = std::make_shared<DownloadProgressView>();
            row.setSubtitleView(progressView);
        }
        progressView->setProgress(item.progress_percent, item.speed_bps, item.eta_sec);
        progressView->setSelected(selected);
        return;
    }

    row.setSubtitleView(nullptr);
    switch (item.status) {
        case DOWNLOADER_STATUS_PENDING:
            row.setSubtitleColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
            row.setSubtitle("Queued");
            break;
        case DOWNLOADER_STATUS_COMPLETE:
            row.setSubtitleColor(Theme_getColor(THEME_ROLE_STATUS_SUCCESS, selected));
            row.setSubtitle("Complete");
            break;
        case DOWNLOADER_STATUS_FAILED:
            row.setSubtitleColor(Theme_getColor(THEME_ROLE_STATUS_ERROR, selected));
            row.setSubtitle("Failed");
            break;
        case DOWNLOADER_STATUS_DOWNLOADING:
            break;
    }
}

bool hasSameIds(const std::vector<DownloaderQueueItem>& a, const std::vector<DownloaderQueueItem>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) {
        if (std::strcmp(a[i].video_id, b[i].video_id) != 0) return false;
    }
    return true;
}

bool hasSameProgress(const std::vector<DownloaderQueueItem>& a, const std::vector<DownloaderQueueItem>& b) {
    for (size_t i = 0; i < a.size(); i++) {
        if (a[i].status != b[i].status || a[i].progress_percent != b[i].progress_percent ||
            a[i].speed_bps != b[i].speed_bps || a[i].eta_sec != b[i].eta_sec) {
            return false;
        }
    }
    return true;
}

/** The rows of a copy of the queue. The id of a row stays with its video. */
class QueueAdapter final : public ListAdapter {
public:
    explicit QueueAdapter(const std::vector<DownloaderQueueItem>& items) : items(items) {}

    int getCount() const override { return static_cast<int>(items.size()); }

    long getItemId(int index) const override {
        const auto [it, added] = ids.try_emplace(items[static_cast<size_t>(index)].video_id,
                                                 static_cast<long>(ids.size() + 1));
        return it->second;
    }

    std::shared_ptr<ListItemView> getView(int index) override {
        auto row = std::make_shared<RichListRowView>(Fonts_getMedium(), Fonts_getSmall());
        updateQueueRow(*row, items[static_cast<size_t>(index)], false);
        return row;
    }

private:
    const std::vector<DownloaderQueueItem>& items;
    mutable std::unordered_map<std::string, long> ids;
};

class DownloaderQueuePageImpl final : public ScreenPageImpl<DownloaderQueuePage, ListScreenView>,
                                      private ListPageListener {
public:
    DownloaderQueuePageImpl() : ScreenPageImpl("Download Queue") {
        emptyState.setMessage("Queue is empty");
        emptyState.setLine("Search and add songs to download");
        getScreenView().setEmptyState(&emptyState);
    }

    std::span<const ButtonRequest> getButtonRequests() const override {
        return ListPageController::getButtonRequests();
    }

    HelpId getHelpId() const override { return HELP_DOWNLOADER_QUEUE; }

    void onEnter() override {
        readQueue(queue);
        getScreenView().setAdapter(adapter);
        list.start();
        keepCursorId();
        showHeaderAndHints();
        getScheduler().postRepeating([this] { refresh(); }, kRefreshMs);
    }

    void resume() override { refresh(); }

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
    void onSelectionChanged(int) override {
        keepCursorId();
        showRows();
    }

    static void readQueue(std::vector<DownloaderQueueItem>& items) {
        items.resize(DOWNLOADER_MAX_QUEUE);
        items.resize(static_cast<size_t>(Downloader_queueCopy(items.data(), DOWNLOADER_MAX_QUEUE)));
    }

    /** Reads the queue again, and changes only what the read changed */
    void refresh() {
        readQueue(freshQueue);
        if (!hasSameIds(queue, freshQueue)) {
            queue.swap(freshQueue);
            reloadRows();
        } else if (!hasSameProgress(queue, freshQueue)) {
            queue.swap(freshQueue);
            showRows();
        }
        showHeaderAndHints();
    }

    /** The worker can remove an item above the cursor, thus the cursor follows the video */
    void reloadRows() {
        list.notifyDataChanged();
        for (size_t i = 0; i < queue.size(); i++) {
            if (cursorId == queue[i].video_id) {
                if (static_cast<int>(i) != list.getSelectedIndex()) list.setSelectedIndex(static_cast<int>(i));
                break;
            }
        }
        keepCursorId();
        showRows();
    }

    void keepCursorId() {
        const int selected = list.getSelectedIndex();
        cursorId = selected >= 0 && selected < static_cast<int>(queue.size()) ? queue[static_cast<size_t>(selected)].video_id : "";
    }

    void showRows() {
        const int selected = list.getSelectedIndex();
        const int count    = std::min(list.getItemCount(), static_cast<int>(queue.size()));
        for (int i = 0; i < count; i++) {
            updateQueueRow(static_cast<RichListRowView&>(list.getItemView(i)), queue[static_cast<size_t>(i)], i == selected);
        }
    }

    void showHeaderAndHints() {
        const DownloaderDownloadStatus status = Downloader_getDownloadStatus();
        if (status.total_items > 0) {
            char title[64];
            std::snprintf(title, sizeof(title), "Downloads (%d/%d)", status.completed_count, status.total_items);
            getScreenView().getTitleView().setText(title);
        } else {
            getScreenView().getTitleView().setText("Download Queue");
        }
        getScreenView().getButtonHintsView().setHints(kLeftHints, queue.empty() ? kEmptyRightHints : kRightHints);
    }

    void removeSelected() {
        const int selected = list.getSelectedIndex();
        if (selected < 0 || selected >= static_cast<int>(queue.size())) return;
        Downloader_queueRemoveById(queue[static_cast<size_t>(selected)].video_id);
        cursorId.clear();
        refresh();
    }

    std::vector<DownloaderQueueItem> queue;
    /** The buffer of the next read, kept to reuse its memory */
    std::vector<DownloaderQueueItem> freshQueue;
    QueueAdapter adapter{queue};
    EmptyStateView emptyState;
    ListPageController list{getScreenView(), getScheduler(), *this};
    std::string cursorId;
};

}  // namespace

std::unique_ptr<UiPageImplBase> DownloaderQueuePage::createPageImpl() const {
    return std::make_unique<DownloaderQueuePageImpl>();
}
