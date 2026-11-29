#include "ui/podcast_search_page.hpp"

#include <cstdio>
#include <memory>
#include <string>
#include <unordered_map>

#include "podcast.h"
#include "toast.h"
#include "ui/confirm_dialog_page.hpp"
#include "ui/page/list_screen_controller.hpp"
#include "ui/page/screen_page.hpp"
#include "ui/view/empty_state_view.hpp"
#include "ui/view/icon_view.hpp"
#include "ui/view/list_adapter.hpp"
#include "ui/view/list_screen_view.hpp"
#include "ui/view/rich_list_row_view.hpp"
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

constexpr const char* kLeftHints[]             = {"START", "CONTROLS", nullptr};
constexpr const char* kSubscribeRightHints[]   = {"X", "REFRESH", "B", "BACK", "A", "SUBSCRIBE", nullptr};
constexpr const char* kUnsubscribeRightHints[] = {"X", "REFRESH", "B", "BACK", "A", "UNSUBSCRIBE", nullptr};
constexpr const char* kEmptyRightHints[]       = {"X", "REFRESH", "B", "BACK", nullptr};
constexpr const char* kLoadingRightHints[]     = {"B", "BACK", nullptr};

int getThumbSize() {
    return SCALE1(PILL_SIZE) * 3 / 2 - SCALE1(4) * 2;
}

/** Right-side checkmark badge shown for a subscribed podcast. */
class SubscribedBadgeView final : public UiView {
public:
    void layout(UiLayoutContext& context) override {
        const int iconSize = SCALE1(14);
        icon.setColor(Theme_getColor(THEME_ROLE_PRIMARY, false));
        context.setSize(UiSize{iconSize, iconSize});
        context.layoutChild(icon, SDL_Rect{0, 0, iconSize, iconSize});
    }

private:
    IconView icon{ICON_COMPLETE};
};

class SearchResultAdapter final : public ListAdapter {
public:
    explicit SearchResultAdapter(PodcastSearchPage::Mode mode) : mode(mode) {}

    int getCount() const override {
        int count = 0;
        if (mode == PodcastSearchPage::Mode::TopShows) {
            Podcast_getTopShows(&count);
        } else {
            Podcast_getSearchResults(&count);
        }
        return count;
    }

    long getItemId(int index) const override {
        std::string key;
        if (mode == PodcastSearchPage::Mode::TopShows) {
            int count               = 0;
            PodcastChartItem* items = Podcast_getTopShows(&count);
            if (index >= 0 && index < count) key = items[index].itunes_id;
        } else {
            int count                    = 0;
            PodcastSearchResult* results = Podcast_getSearchResults(&count);
            if (index >= 0 && index < count) {
                key = results[index].itunes_id[0] ? results[index].itunes_id : results[index].feed_url;
            }
        }
        const auto [it, added] = ids.try_emplace(key, static_cast<long>(ids.size() + 1));
        return it->second;
    }

    std::shared_ptr<ListItemView> getView(int index) override {
        auto row = std::make_shared<RichListRowView>(Fonts_getMedium(), Fonts_getSmall());
        syncRow(*row, index);
        return row;
    }

    void syncRow(RichListRowView& row, int index) const {
        const char* title    = "";
        const char* author   = "";
        const char* itunesId = "";
        const char* artUrl   = "";
        bool subscribed      = false;
        if (mode == PodcastSearchPage::Mode::TopShows) {
            int count               = 0;
            PodcastChartItem* items = Podcast_getTopShows(&count);
            if (index >= 0 && index < count) {
                title      = items[index].title;
                author     = items[index].author;
                itunesId   = items[index].itunes_id;
                artUrl     = items[index].artwork_url;
                subscribed = itunesId[0] && Podcast_isSubscribedByItunesId(itunesId);
            }
        } else {
            int count                    = 0;
            PodcastSearchResult* results = Podcast_getSearchResults(&count);
            if (index >= 0 && index < count) {
                title      = results[index].title;
                author     = results[index].author;
                itunesId   = results[index].itunes_id;
                artUrl     = results[index].artwork_url;
                subscribed = results[index].feed_url[0] && Podcast_isSubscribed(results[index].feed_url);
            }
        }
        row.setTitle(title);
        row.setSubtitle(author);
        row.setThumbnailPlaceholder(itunesId[0] != '\0' && artUrl[0] != '\0');
        row.setThumbnail(Podcast_getCachedThumbnail(itunesId));
        if (subscribed) {
            if (!row.getRightView()) row.setRightView(std::make_shared<SubscribedBadgeView>());
        } else {
            row.setRightView(nullptr);
        }
    }

private:
    PodcastSearchPage::Mode mode;
    mutable std::unordered_map<std::string, long> ids;
};

class PodcastSearchPageImpl final : public ScreenPageImpl<PodcastSearchPage, ListScreenView>,
                                    private ListScreenListener {
public:
    PodcastSearchPageImpl(PodcastSearchPage::Mode mode, std::string query)
        : ScreenPageImpl(mode == PodcastSearchPage::Mode::TopShows ? "Top Shows" : "Search Results"),
          mode(mode),
          query(std::move(query)),
          adapter(mode) {
        getScreenView().setEmptyState(&emptyState);
    }

    std::span<const ButtonRequest> getButtonRequests() const override {
        return ListScreenController::getButtonRequests();
    }

    HelpId getHelpId() const override {
        return mode == PodcastSearchPage::Mode::TopShows ? HELP_PODCAST_TOP_SHOWS : HELP_PODCAST_SEARCH_RESULTS;
    }

    void onEnter() override {
        getScreenView().setAdapter(adapter);
        if (mode == PodcastSearchPage::Mode::TopShows) {
            Podcast_loadCharts(nullptr);
        } else {
            Podcast_startSearch(query.c_str());
        }
        list.start();
        updateState();
    }

    void onTick() override {
        Podcast_update();
        if (subscribeState == SubscribeState::PendingDraw) {
            subscribeState = SubscribeState::ReadyToRun;
            return;
        }
        if (subscribeState == SubscribeState::ReadyToRun) {
            subscribeState         = SubscribeState::Idle;
            subscribeToast         = TOAST_TOKEN_NONE;
            const std::string fUrl = std::move(pendingSubFeedUrl);
            const std::string itId = std::move(pendingSubItunesId);
            pendingSubFeedUrl.clear();
            pendingSubItunesId.clear();
            const int res = !fUrl.empty() ? Podcast_subscribe(fUrl.c_str())
                                          : Podcast_subscribeFromItunes(itId.c_str());
            if (res == 0) {
                Toast_show("Subscribed!", TOAST_DURATION);
            } else {
                const char* err = Podcast_getError();
                Toast_show((err && err[0]) ? err : "Subscribe failed", TOAST_DURATION);
            }
            syncAllRows();
            updateHints();
            return;
        }
        const bool loading   = isLoading();
        const bool completed = isCompleted();
        if (loading != wasLoading || (completed && !wasCompleted)) {
            list.notifyDataChanged();
            updateState();
            wasLoading   = loading;
            wasCompleted = completed;
            return;
        }
        wasCompleted = completed;
        if (!loading && fetchVisibleArtwork()) syncAllRows();
    }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (!isBusy() && list.onButtonEvent(event)) return true;
        if (event.isSingleButton(Button::A) && !isBusy() && adapter.getCount() > 0) {
            activateSelected();
            return true;
        }
        if (event.isSingleButton(Button::X) && !isBusy()) {
            refresh();
            return true;
        }
        if (event.isSingleButton(Button::B)) {
            if (subscribeState != SubscribeState::Idle) {
                subscribeState = SubscribeState::Idle;
                pendingSubFeedUrl.clear();
                pendingSubItunesId.clear();
                Toast_dismiss(subscribeToast);
                subscribeToast = TOAST_TOKEN_NONE;
            }
            if (mode == PodcastSearchPage::Mode::Search) Podcast_cancelSearch();
            close();
            return true;
        }
        return false;
    }

private:
    enum class SubscribeState : uint8_t { Idle, PendingDraw, ReadyToRun };

    void onSelectionChanged(int) override {
        syncAllRows();
        updateHints();
    }

    bool isLoading() const {
        if (mode == PodcastSearchPage::Mode::TopShows) return Podcast_getChartsStatus()->loading;
        return Podcast_getSearchStatus()->searching;
    }

    bool isBusy() const { return isLoading() || subscribeState != SubscribeState::Idle; }

    bool isCompleted() const {
        if (mode == PodcastSearchPage::Mode::TopShows) return Podcast_getChartsStatus()->completed;
        return Podcast_getSearchStatus()->completed;
    }

    const char* getErrorMessage() const {
        if (mode == PodcastSearchPage::Mode::TopShows) return Podcast_getChartsStatus()->error_message;
        return Podcast_getSearchStatus()->error_message;
    }

    bool isItemSubscribed(int index, int& subIndexOut, std::string& titleOut, std::string& feedUrlOut,
                          std::string& itunesIdOut) const {
        subIndexOut = -1;
        if (mode == PodcastSearchPage::Mode::TopShows) {
            int count               = 0;
            PodcastChartItem* items = Podcast_getTopShows(&count);
            if (index < 0 || index >= count) return false;
            titleOut    = items[index].title;
            itunesIdOut = items[index].itunes_id;
            if (!itunesIdOut.empty() && Podcast_isSubscribedByItunesId(itunesIdOut.c_str())) {
                int subCount       = 0;
                PodcastFeed* feeds = Podcast_getSubscriptions(&subCount);
                for (int i = 0; i < subCount; i++) {
                    if (feeds[i].itunes_id[0] && itunesIdOut == feeds[i].itunes_id) {
                        subIndexOut = i;
                        return true;
                    }
                }
            }
            return false;
        }
        int count                    = 0;
        PodcastSearchResult* results = Podcast_getSearchResults(&count);
        if (index < 0 || index >= count) return false;
        titleOut    = results[index].title;
        feedUrlOut  = results[index].feed_url;
        itunesIdOut = results[index].itunes_id;
        if (!feedUrlOut.empty() && Podcast_isSubscribed(feedUrlOut.c_str())) {
            int subCount       = 0;
            PodcastFeed* feeds = Podcast_getSubscriptions(&subCount);
            for (int i = 0; i < subCount; i++) {
                if (feedUrlOut == feeds[i].feed_url) {
                    subIndexOut = i;
                    return true;
                }
            }
        }
        return false;
    }

    bool fetchVisibleArtwork() {
        const int count = adapter.getCount();
        if (count <= 0) return false;
        const int first = list.getFirstVisibleIndex();
        const int last  = list.getLastVisibleIndex();
        if (first < 0 || last < first) return false;
        const int end       = std::min(last, count - 1);
        const int thumbSize = getThumbSize();
        for (int i = first; i <= end; i++) {
            const char* itunesId = nullptr;
            const char* artUrl   = nullptr;
            if (mode == PodcastSearchPage::Mode::TopShows) {
                PodcastChartItem* items = Podcast_getTopShows(nullptr);
                itunesId                = items[i].itunes_id;
                artUrl                  = items[i].artwork_url;
            } else {
                PodcastSearchResult* results = Podcast_getSearchResults(nullptr);
                itunesId                     = results[i].itunes_id;
                artUrl                       = results[i].artwork_url;
            }
            if (Podcast_fetchArtworkOne(itunesId, artUrl, thumbSize)) return true;
        }
        return false;
    }

    void syncAllRows() {
        const int count = list.getItemCount();
        for (int i = 0; i < count; i++) {
            adapter.syncRow(static_cast<RichListRowView&>(list.getItemView(i)), i);
        }
    }

    void updateState() {
        const bool loading = isLoading();
        if (loading) {
            emptyState.setMessage(mode == PodcastSearchPage::Mode::TopShows ? "Loading..." : "Searching...");
            emptyState.setLine("");
            getScreenView().setEmptyStateForced(true);
        } else {
            getScreenView().setEmptyStateForced(false);
            const char* err        = getErrorMessage();
            const char* fallback   = mode == PodcastSearchPage::Mode::TopShows ? "No shows available" : "No results found";
            emptyState.setMessage((err && err[0]) ? err : fallback);
            emptyState.setLine("");
        }
        syncAllRows();
        updateHints();
    }

    void updateHints() {
        if (isLoading()) {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kLoadingRightHints);
            return;
        }
        if (adapter.getCount() == 0) {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kEmptyRightHints);
            return;
        }
        int subIdx = -1;
        std::string title;
        std::string feedUrl;
        std::string itunesId;
        const bool subscribed = isItemSubscribed(list.getSelectedIndex(), subIdx, title, feedUrl, itunesId);
        getScreenView().getButtonHintsView().setHints(kLeftHints,
                                                      subscribed ? kUnsubscribeRightHints : kSubscribeRightHints);
    }

    void activateSelected() {
        const int sel = list.getSelectedIndex();
        int subIdx    = -1;
        std::string title;
        std::string feedUrl;
        std::string itunesId;
        if (isItemSubscribed(sel, subIdx, title, feedUrl, itunesId) && subIdx >= 0) {
            getNavigator().openForResult(ConfirmDialogPage(title, "Unsubscribe?"), [this, subIdx](const bool& yes) {
                if (!yes) return;
                Podcast_unsubscribe(subIdx);
                Toast_show("Unsubscribed", TOAST_DURATION);
                syncAllRows();
                updateHints();
            });
            return;
        }

        pendingSubFeedUrl  = feedUrl;
        pendingSubItunesId = itunesId;
        subscribeState     = SubscribeState::PendingDraw;
        subscribeToast     = Toast_showScreenBound("Subscribing...", TOAST_DURATION_FOREVER);
    }

    void refresh() {
        getNavigator().openForResult(WifiDialogPage{}, [this](const bool& connected) {
            if (!connected) return;
            if (mode == PodcastSearchPage::Mode::TopShows) {
                Podcast_clearChartsCache();
                Podcast_loadCharts(nullptr);
            } else {
                Podcast_startSearch(query.c_str());
            }
            Toast_show("Refreshing...", TOAST_DURATION);
            list.notifyDataChanged();
            updateState();
            wasLoading   = true;
            wasCompleted = false;
        });
    }

    PodcastSearchPage::Mode mode;
    std::string query;
    SearchResultAdapter adapter;
    EmptyStateView emptyState;
    ListScreenController list{getScreenView(), getScheduler(), *this};
    bool wasLoading            = false;
    bool wasCompleted          = false;
    SubscribeState subscribeState = SubscribeState::Idle;
    ToastToken subscribeToast     = TOAST_TOKEN_NONE;
    std::string pendingSubFeedUrl;
    std::string pendingSubItunesId;
};

}  // namespace

std::unique_ptr<UiPageImplBase> PodcastSearchPage::createPageImpl() const {
    return std::make_unique<PodcastSearchPageImpl>(mode, query);
}
