#include "ui/podcast_page.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "background.h"
#include "podcast.h"
#include "toast.h"
#include "ui/confirm_dialog_page.hpp"
#include "ui/page/list_screen_controller.hpp"
#include "ui/page/screen_page.hpp"
#include "ui/podcast_downloads_page.hpp"
#include "ui/podcast_episodes_page.hpp"
#include "ui/podcast_manage_page.hpp"
#include "ui/podcast_playing_page.hpp"
#include "ui/view/empty_state_view.hpp"
#include "ui/view/list_adapter.hpp"
#include "ui/view/list_screen_view.hpp"
#include "ui/view/list_section_header_view.hpp"
#include "ui/view/rich_list_row_view.hpp"
#include "ui/view/text_view.hpp"
#include "ui_fonts.h"
#include "ui_podcast.h"
#include "ui_theme.h"
#include "wifi.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

using namespace input;

namespace {

constexpr int kTypeSectionHeader = 0;
constexpr int kTypeRow           = 1;

constexpr uint32_t kThumbnailPreloadBudgetMs = 100;

constexpr const char* kLeftHints[]            = {"START", "CONTROLS", nullptr};
constexpr const char* kEmptyRightHints[]      = {"Y", "MANAGE", "B", "BACK", nullptr};
constexpr const char* kPlayRightHints[]       = {"B", "BACK", "A", "PLAY", "Y", "MANAGE", nullptr};
constexpr const char* kSelectRightHints[]     = {"B", "BACK", "A", "SELECT", "Y", "MANAGE", nullptr};
constexpr const char* kOpenRightHints[]       = {"B", "BACK", "A", "OPEN", "Y", "MANAGE", nullptr};

/** Subtitle with episode count and a highlighted "N New" suffix for Subscriptions. */
class SubscriptionSubtitleView final : public UiView {
public:
    SubscriptionSubtitleView() : countText(Fonts_getSmall(), true), newText(Fonts_getTiny(), false) {}

    void configure(const std::string& epText, int newCount, bool selected) {
        showNew = newCount > 0;
        countText.setText(epText);
        countText.setColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
        if (showNew) {
            char label[24];
            std::snprintf(label, sizeof(label), "%d New", newCount);
            newText.setText(label);
            newText.setColor(Theme_getColor(THEME_ROLE_PRIMARY, selected));
        }
    }

    void layout(UiLayoutContext& context) override {
        const UiSize max  = context.getMaxSize();
        const int smallH  = TTF_FontHeight(Fonts_getSmall());
        UiLayoutContext m = context.createMeasuringContext();
        const int countW  = m.layoutChild(countText, SDL_Rect{0, 0, max.w, smallH}).getSize().w;
        const int shownW  = std::min(countW, max.w);
        context.layoutChild(countText, SDL_Rect{0, 0, shownW, smallH});
        int totalW = shownW;
        if (showNew && shownW + SCALE1(4) < max.w) {
            const int x      = shownW + SCALE1(4);
            const UiSize nSz = m.layoutChild(newText, SDL_Rect{0, 0, max.w - x, smallH}).getSize();
            context.layoutChild(newText, SDL_Rect{x, (smallH - nSz.h) / 2, nSz.w, nSz.h});
            totalW = x + nSz.w;
        }
        context.setSize(UiSize{totalW, smallH});
    }

private:
    TextView countText;
    TextView newText;
    bool showNew = false;
};

struct HomeItem {
    enum class Kind : uint8_t { ContinueHeader, ContinueRow, SubHeader, SubRow, DownloadsRow };
    Kind kind;
    int dataIndex;
    std::string key;
    bool hasThumbnail = false;
};

class PodcastHomeAdapter final : public ListAdapter {
public:
    void rebuild() {
        entries.clear();
        const int clRaw    = Podcast_getContinueListeningCount();
        const int clCount  = std::min(clRaw, PODCAST_CONTINUE_LISTENING_DISPLAY);
        const int subCount = Podcast_getSubscriptionCount();
        int dlCount        = 0;
        Podcast_getDownloadQueue(&dlCount);

        if (clCount > 0) {
            entries.push_back({HomeItem::Kind::ContinueHeader, 0, "hdr:cl"});
            for (int i = 0; i < clCount; i++) {
                ContinueListeningEntry* cl = Podcast_getContinueListening(i);
                const std::string key      = cl ? std::string("cl:") + cl->feed_url + '\n' + cl->episode_guid
                                                : "cl:" + std::to_string(i);
                entries.push_back({HomeItem::Kind::ContinueRow, i, key});
            }
        }
        if (subCount > 0) {
            entries.push_back({HomeItem::Kind::SubHeader, 0, "hdr:sub"});
            PodcastFeed* feeds = Podcast_getSubscriptions(nullptr);
            for (int i = 0; i < subCount; i++) {
                const bool hasArt = Podcast_getCachedThumbnail(feeds[i].feed_id) != nullptr ||
                                    Podcast_hasThumbnailFile(feeds[i].feed_id);
                entries.push_back({HomeItem::Kind::SubRow, i, std::string("sub:") + feeds[i].feed_id, hasArt});
            }
        }
        if (dlCount > 0) {
            entries.push_back({HomeItem::Kind::DownloadsRow, dlCount, "dl"});
        }
    }

    const HomeItem* getEntry(int index) const {
        if (index < 0 || index >= getCount()) return nullptr;
        return &entries[static_cast<size_t>(index)];
    }

    int getCount() const override { return static_cast<int>(entries.size()); }

    bool isSelectable(int index) const override {
        const HomeItem* item = getEntry(index);
        if (!item) return false;
        return item->kind != HomeItem::Kind::ContinueHeader && item->kind != HomeItem::Kind::SubHeader;
    }

    int getItemType(int index) const override {
        return isSelectable(index) ? kTypeRow : kTypeSectionHeader;
    }

    long getItemId(int index) const override {
        const HomeItem* item   = getEntry(index);
        const std::string& key = item ? item->key : std::string{};
        const auto [it, added] = ids.try_emplace(key, static_cast<long>(ids.size() + 1));
        return it->second;
    }

    std::shared_ptr<ListItemView> getView(int index) override {
        const HomeItem* item = getEntry(index);
        if (!item) return std::make_shared<ListSectionHeaderView>(Fonts_getSmall());
        if (item->kind == HomeItem::Kind::ContinueHeader) {
            auto hdr = std::make_shared<ListSectionHeaderView>(Fonts_getSmall());
            hdr->setText("Continue Listening");
            return hdr;
        }
        if (item->kind == HomeItem::Kind::SubHeader) {
            const int topGap = Podcast_getContinueListeningCount() > 0 ? SCALE1(4) : 0;
            auto hdr         = std::make_shared<ListSectionHeaderView>(Fonts_getSmall(), topGap);
            hdr->setText("Subscriptions");
            return hdr;
        }
        auto row = std::make_shared<RichListRowView>(Fonts_getMedium(), Fonts_getSmall());
        syncRow(*row, index, false);
        return row;
    }

    void syncRow(RichListRowView& row, int index, bool selected) const {
        const HomeItem* item = getEntry(index);
        if (!item) return;
        if (item->kind == HomeItem::Kind::ContinueRow) {
            ContinueListeningEntry* cl = Podcast_getContinueListening(item->dataIndex);
            if (!cl) return;
            row.setTitle(cl->episode_title);
            row.setSubtitleView(nullptr);
            row.setSubtitleColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
            row.setSubtitle(cl->feed_title);
            row.setThumbnailPlaceholder(false);
            row.setThumbnail(nullptr);
        } else if (item->kind == HomeItem::Kind::SubRow) {
            PodcastFeed* feed = Podcast_getSubscription(item->dataIndex);
            if (!feed) return;
            row.setTitle(feed->title);
            row.setThumbnailPlaceholder(item->hasThumbnail);
            row.setThumbnail(Podcast_getCachedThumbnail(feed->feed_id));
            char epStr[64];
            std::snprintf(epStr, sizeof(epStr), "%d Episodes", feed->episode_count);
            if (feed->new_episode_count > 0) {
                auto sub = std::static_pointer_cast<SubscriptionSubtitleView>(row.getSubtitleView());
                if (!sub) {
                    sub = std::make_shared<SubscriptionSubtitleView>();
                    row.setSubtitleView(sub);
                }
                sub->configure(epStr, feed->new_episode_count, selected);
            } else {
                row.setSubtitleView(nullptr);
                row.setSubtitleColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
                row.setSubtitle(epStr);
            }
        } else if (item->kind == HomeItem::Kind::DownloadsRow) {
            int dlCount = 0;
            Podcast_getDownloadQueue(&dlCount);
            char dlSub[64];
            std::snprintf(dlSub, sizeof(dlSub), "%d Episode%s", dlCount, dlCount != 1 ? "s" : "");
            row.setTitle("Downloads");
            row.setSubtitleView(nullptr);
            row.setSubtitleColor(Theme_getColor(THEME_ROLE_SECONDARY, selected));
            row.setSubtitle(dlSub);
            row.setThumbnailPlaceholder(false);
            row.setThumbnail(nullptr);
        }
    }

private:
    std::vector<HomeItem> entries;
    mutable std::unordered_map<std::string, long> ids;
};

class PodcastPageImpl final : public ScreenPageImpl<PodcastPage, ListScreenView>, private ListScreenListener {
public:
    PodcastPageImpl() : ScreenPageImpl("Podcasts") {
        emptyState.setMessage("No podcasts subscribed");
        emptyState.setLine("Press Y to manage podcasts");
        getScreenView().setEmptyState(&emptyState);
    }

    std::span<const ButtonRequest> getButtonRequests() const override {
        return ListScreenController::getButtonRequests();
    }

    HelpId getHelpId() const override { return HELP_PODCAST_MENU; }

    void onEnter() override {
        Podcast_init();
        static bool autoRefreshed = false;
        if (!autoRefreshed && Wifi_isConnected() && Podcast_getSubscriptionCount() > 0) {
            Podcast_startRefreshAll();
            autoRefreshed = true;
        }
        const bool openingPlaying = Background_getActive() == BG_PODCAST && Podcast_isActive();
        if (!openingPlaying) {
            const uint32_t preloadStart = SDL_GetTicks();
            while (SDL_GetTicks() - preloadStart < kThumbnailPreloadBudgetMs && Podcast_loadPendingThumbnails()) {
            }
        }
        int dlCount = 0;
        Podcast_getDownloadQueue(&dlCount);
        lastDlCount = dlCount;
        adapter.rebuild();
        getScreenView().setAdapter(adapter);
        list.start();
        captureContinueListening();
        syncAllRows();
        updateHints();
        if (openingPlaying) {
            getNavigator().open(PodcastPlayingPage{-1, -1, false});
        }
    }

    void resume() override { reload(); }

    void onExit() override {
        if (Podcast_isActive() || Podcast_isDownloading()) {
            Podcast_saveSubscriptions();
            Podcast_flushProgress();
            if (Podcast_isActive()) Background_setActive(BG_PODCAST);
        } else {
            Podcast_cleanup();
        }
    }

    void onTick() override {
        Podcast_update();

        if (Podcast_checkRefreshCompleted()) {
            Podcast_saveSubscriptions();
            reload();
            return;
        }

        int dlCount = 0;
        Podcast_getDownloadQueue(&dlCount);
        if (dlCount != lastDlCount || continueListeningChanged()) {
            lastDlCount = dlCount;
            reload();
            return;
        }
        const bool thumbLoaded = Podcast_loadPendingThumbnails();
        if (dlCount > 0 || thumbLoaded) syncAllRows();
    }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (list.onButtonEvent(event)) return true;
        if (event.isSingleButton(Button::A) && adapter.getCount() > 0) {
            activateSelected();
            return true;
        }
        if (event.isSingleButton(Button::X) && adapter.getCount() > 0) {
            confirmUnsubscribe();
            return true;
        }
        if (event.isSingleButton(Button::Y)) {
            getNavigator().open(PodcastManagePage{});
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
        syncAllRows();
        updateHints();
    }

    void captureContinueListening() {
        const int clCount = std::min(Podcast_getContinueListeningCount(), PODCAST_CONTINUE_LISTENING_DISPLAY);
        lastClKeys.clear();
        for (int i = 0; i < clCount; i++) {
            ContinueListeningEntry* cl = Podcast_getContinueListening(i);
            lastClKeys.push_back(cl ? std::string(cl->feed_url) + '\n' + cl->episode_guid : "");
        }
    }

    bool continueListeningChanged() const {
        const int clCount = std::min(Podcast_getContinueListeningCount(), PODCAST_CONTINUE_LISTENING_DISPLAY);
        if (static_cast<size_t>(clCount) != lastClKeys.size()) return true;
        for (int i = 0; i < clCount; i++) {
            ContinueListeningEntry* cl = Podcast_getContinueListening(i);
            const std::string key      = cl ? std::string(cl->feed_url) + '\n' + cl->episode_guid : "";
            if (key != lastClKeys[static_cast<size_t>(i)]) return true;
        }
        return false;
    }

    void reload() {
        int dlCount = 0;
        Podcast_getDownloadQueue(&dlCount);
        lastDlCount = dlCount;
        captureContinueListening();
        adapter.rebuild();
        list.notifyDataChanged();
        syncAllRows();
        updateHints();
    }

    void syncAllRows() {
        const int count = list.getItemCount();
        const int sel   = list.getSelectedIndex();
        for (int i = 0; i < count; i++) {
            if (adapter.isSelectable(i)) {
                adapter.syncRow(static_cast<RichListRowView&>(list.getItemView(i)), i, i == sel);
            }
        }
    }

    void updateHints() {
        const HomeItem* item = adapter.getEntry(list.getSelectedIndex());
        if (!item) {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kEmptyRightHints);
            return;
        }
        if (item->kind == HomeItem::Kind::DownloadsRow) {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kOpenRightHints);
        } else if (item->kind == HomeItem::Kind::ContinueRow) {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kPlayRightHints);
        } else {
            getScreenView().getButtonHintsView().setHints(kLeftHints, kSelectRightHints);
        }
    }

    void activateSelected() {
        const HomeItem* item = adapter.getEntry(list.getSelectedIndex());
        if (!item) return;
        if (item->kind == HomeItem::Kind::DownloadsRow) {
            getNavigator().open(PodcastDownloadsPage{});
            return;
        }
        if (item->kind == HomeItem::Kind::SubRow) {
            getNavigator().open(PodcastEpisodesPage{item->dataIndex});
            return;
        }
        if (item->kind == HomeItem::Kind::ContinueRow) {
            ContinueListeningEntry* cl = Podcast_getContinueListening(item->dataIndex);
            if (!cl) return;
            const int fi = Podcast_findFeedIndex(cl->feed_url);
            if (fi < 0) {
                Toast_show("Podcast not found", TOAST_DURATION);
                return;
            }
            PodcastFeed* feed = Podcast_getSubscription(fi);
            int epIdx         = -1;
            if (feed) {
                for (int e = 0; e < feed->episode_count; e++) {
                    PodcastEpisode* ep = Podcast_getEpisode(fi, e);
                    if (ep && std::strcmp(ep->guid, cl->episode_guid) == 0) {
                        epIdx = e;
                        break;
                    }
                }
            }
            if (!feed || epIdx < 0 || !Podcast_episodeFileExists(feed, epIdx)) {
                Toast_show("Episode not available", TOAST_DURATION);
                return;
            }
            Background_stopAll();
            const int loadResult = Podcast_loadAndSeek(feed, epIdx);
            if (loadResult < 0) {
                Toast_show("Failed to play", TOAST_DURATION);
                return;
            }
            Podcast_updateContinueListening(feed->feed_url, feed->feed_id, cl->episode_guid, cl->episode_title,
                                            feed->title, feed->artwork_url);
            getNavigator().open(PodcastPlayingPage{fi, epIdx, loadResult == 1});
        }
    }

    void confirmUnsubscribe() {
        const HomeItem* item = adapter.getEntry(list.getSelectedIndex());
        if (!item || item->kind != HomeItem::Kind::SubRow) return;
        const int subIdx  = item->dataIndex;
        PodcastFeed* feed = Podcast_getSubscription(subIdx);
        if (!feed) return;
        getNavigator().openForResult(ConfirmDialogPage(feed->title, "Unsubscribe?"), [this, subIdx](const bool& yes) {
            if (!yes) return;
            Podcast_unsubscribe(subIdx);
            Toast_show("Unsubscribed", TOAST_DURATION);
            reload();
        });
    }

    PodcastHomeAdapter adapter;
    EmptyStateView emptyState;
    ListScreenController list{getScreenView(), getScheduler(), *this};
    int lastDlCount = -1;
    std::vector<std::string> lastClKeys;
};

}  // namespace

std::unique_ptr<UiPageImplBase> PodcastPage::createPageImpl() const {
    return std::make_unique<PodcastPageImpl>();
}
