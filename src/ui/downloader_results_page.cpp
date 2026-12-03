#include "ui/downloader_results_page.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "downloader.h"
#include "toast.h"
#include "ui/page/menu_page.hpp"
#include "ui/view/empty_state_view.hpp"

namespace {

constexpr const char* kSearchingHints[] = {"B", "BACK", nullptr};

/** The queue changes rarely, thus the marks of the rows follow it at this period */
constexpr uint32_t kQueueRefreshMs = 1000;

/** The rows of the results: the title, the duration, and the download icon while the result is in the queue */
class ResultMenuAdapter final : public MenuAdapter {
public:
    /** Called with the position of a row that the user selects */
    std::function<void(int)> onDownload;

    /** Keeps a copy of the first `count` items of `results` */
    void setResults(const DownloaderResult* results, int count) { this->results.assign(results, results + count); }

    const DownloaderResult& getResult(int index) const { return results[static_cast<size_t>(index)]; }

protected:
    std::vector<long> loadRowIds() const override {
        std::vector<long> ids;
        ids.reserve(results.size());
        for (size_t i = 0; i < results.size(); i++) ids.push_back(static_cast<long>(i));
        return ids;
    }

    MenuRow loadRow(long id) const override {
        const DownloaderResult& result = getResult(static_cast<int>(id));
        const bool queued              = Downloader_isInQueue(result.video_id);
        MenuRow row{
            .id         = id,
            .label      = result.title,
            .onSelect   = [this, id] { onDownload(static_cast<int>(id)); },
            .badge      = queued ? ICON_DOWNLOAD : ICON_NONE,
            .selectText = queued ? "QUEUED" : nullptr,
        };
        if (result.duration_sec > 0) {
            char duration[16];
            std::snprintf(duration, sizeof(duration), "%d:%02d", result.duration_sec / 60, result.duration_sec % 60);
            row.secondaryText = duration;
        }
        return row;
    }

private:
    std::vector<DownloaderResult> results;
};

class DownloaderResultsPageImpl final : public MenuPageImpl<DownloaderResultsPage> {
public:
    explicit DownloaderResultsPageImpl(std::string query)
        : MenuPageImpl("Results: " + query, HELP_DOWNLOADER_RESULTS), query(std::move(query)) {
        rows.onDownload = [this](int index) { download(index); };
        setSelectText("DOWNLOAD");
        emptyState.setMessage("Searching...");
        emptyState.setLine("Please wait...");
        setEmptyState(emptyState, kSearchingHints);
    }

    HelpId getHelpId() const override { return searching ? HELP_DOWNLOADER_SEARCHING : HELP_DOWNLOADER_RESULTS; }

    void onEnter() override {
        start(rows);
        if (Downloader_startSearch(query.c_str()) != 0) {
            Toast_show("Search already in progress", TOAST_DURATION);
            close();
            return;
        }
        searching = true;
    }

    void onExit() override {
        if (searching) Downloader_cancelSearch();
    }

    void onTick() override {
        if (!searching) return;
        Downloader_update();
        const DownloaderSearchStatus status = Downloader_getSearchStatus();
        if (!status.completed) return;
        searching = false;
        if (status.result_count <= 0) {
            Toast_show(status.error_message[0] ? status.error_message : "No results found", TOAST_DURATION);
            close();
            return;
        }
        rows.setResults(Downloader_getSearchResults(), std::min(status.result_count, DOWNLOADER_MAX_RESULTS));
        rows.reload();
        // The worker removes a completed item from the queue
        getScheduler().postRepeating([this] { rows.reload(); }, kQueueRefreshMs);
    }

private:
    void download(int index) {
        const DownloaderResult& result = rows.getResult(index);
        if (Downloader_isInQueue(result.video_id)) {
            Toast_show("Already in queue", TOAST_DURATION);
        } else if (Downloader_isDownloaded(result.title)) {
            Toast_show("Already downloaded", TOAST_DURATION);
        } else {
            const int added = Downloader_queueAdd(result.video_id, result.title);
            if (added == 1) {
                // The add starts the download thread
                Toast_show(Downloader_isDownloading() ? "Added to queue" : "Downloading...", TOAST_DURATION);
            } else if (added == -1) {
                Toast_show("Queue is full", TOAST_DURATION);
            }
        }
        rows.reload(index);
    }

    std::string query;
    ResultMenuAdapter rows;
    EmptyStateView emptyState;
    bool searching = false;
};

}  // namespace

std::unique_ptr<UiPageImplBase> DownloaderResultsPage::createPageImpl() const {
    return std::make_unique<DownloaderResultsPageImpl>(query);
}
