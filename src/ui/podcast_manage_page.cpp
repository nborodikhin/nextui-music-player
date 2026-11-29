#include "ui/podcast_manage_page.hpp"

#include <memory>
#include <string>

#include "podcast.h"
#include "ui/keyboard_page.hpp"
#include "ui/page/menu_page.hpp"
#include "ui/podcast_search_page.hpp"
#include "ui/wifi_dialog_page.hpp"

namespace {

/** Kept in memory for the app run so reopening Search shows the last query. */
std::string lastSearchQuery;

class PodcastManagePageImpl final : public MenuPageImpl<PodcastManagePage> {
public:
    PodcastManagePageImpl() : MenuPageImpl("Manage Podcasts", HELP_PODCAST_MANAGE) {
        rows.setRows({
            {
                .id       = 0,
                .label    = "Search",
                .onSelect = [this] { openSearch(); },
            },
            {
                .id       = 1,
                .label    = "Top Shows",
                .onSelect = [this] { openTopShows(); },
            },
        });
    }

    void onEnter() override { start(rows); }

    void onTick() override { Podcast_update(); }

private:
    void openSearch() {
        getNavigator().openForResult(WifiDialogPage{}, [this](const bool& connected) {
            if (!connected) return;
            getNavigator().openForResult(KeyboardPage("Search podcasts", PODCAST_MAX_TITLE - 1, lastSearchQuery),
                                         [this](const std::string& query) {
                                             if (query.empty()) return;
                                             lastSearchQuery = query;
                                             getNavigator().open(PodcastSearchPage::search(lastSearchQuery));
                                         });
        });
    }

    void openTopShows() {
        getNavigator().openForResult(WifiDialogPage{}, [this](const bool& connected) {
            if (!connected) return;
            getNavigator().open(PodcastSearchPage::topShows());
        });
    }

    ArrayMenuAdapter rows;
};

}  // namespace

std::unique_ptr<UiPageImplBase> PodcastManagePage::createPageImpl() const {
    return std::make_unique<PodcastManagePageImpl>();
}
