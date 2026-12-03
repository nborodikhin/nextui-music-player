#include "ui/downloader_page.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "downloader.h"
#include "ui/downloader_queue_page.hpp"
#include "ui/downloader_results_page.hpp"
#include "ui/keyboard_page.hpp"
#include "ui/page/menu_page.hpp"

namespace {

constexpr long kSearchRowId = 0;
constexpr long kQueueRowId  = 1;

constexpr size_t kMaxQueryBytes = 255;

/** The count of the queue changes rarely */
constexpr uint32_t kQueueRefreshMs = 1000;

/** The last query that the user confirmed, kept until the app stops */
std::string lastSearchQuery;

/** The rows of the menu. The Download Queue row shows the count of the queue. */
class DownloaderMenuAdapter final : public MenuAdapter {
public:
    std::function<void()> onSearch;
    std::function<void()> onQueue;

protected:
    std::vector<long> loadRowIds() const override { return {kSearchRowId, kQueueRowId}; }

    MenuRow loadRow(long id) const override {
        if (id == kSearchRowId) {
            return MenuRow{
                .id       = id,
                .label    = "Search Music",
                .onSelect = [this] { onSearch(); },
            };
        }
        const int count = Downloader_queueCount();
        return MenuRow{
            .id       = id,
            .label    = count > 0 ? "Download Queue (" + std::to_string(count) + ")" : "Download Queue",
            .onSelect = [this] { onQueue(); },
        };
    }
};

class DownloaderPageImpl final : public MenuPageImpl<DownloaderPage> {
public:
    DownloaderPageImpl() : MenuPageImpl("Downloader", HELP_DOWNLOADER_MENU) {
        rows.onSearch = [this] { openSearch(); };
        rows.onQueue  = [this] { getNavigator().open(DownloaderQueuePage{}); };
    }

    void onEnter() override {
        // The caller waits for Wi-Fi and installs the helpers before it opens the Downloader
        if (Downloader_init() != 0) {
            close();
            return;
        }
        Downloader_refreshIndex();
        start(rows);
        getScheduler().postRepeating([this] { rows.reload(kQueueRowId); }, kQueueRefreshMs);
        if (Downloader_isDownloading()) getNavigator().open(DownloaderQueuePage{});
    }

    void resume() override { rows.reload(kQueueRowId); }

    void onExit() override {
        if (Downloader_isDownloading()) {
            // The download goes on in the background
            Downloader_saveQueue();
        } else {
            Downloader_cleanup();
        }
    }

private:
    void openSearch() {
        getNavigator().openForResult(KeyboardPage("Search:", kMaxQueryBytes, lastSearchQuery),
                                     [this](const std::string& query) {
                                         if (query.empty()) return;
                                         lastSearchQuery = query;
                                         getNavigator().open(DownloaderResultsPage(query));
                                     });
    }

    DownloaderMenuAdapter rows;
};

}  // namespace

std::unique_ptr<UiPageImplBase> DownloaderPage::createPageImpl() const {
    return std::make_unique<DownloaderPageImpl>();
}
