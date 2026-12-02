#include "ui/playlists_page.hpp"

#include <functional>
#include <string>
#include <vector>

#include "filedb.h"
#include "playlist_m3u.h"
#include "toast.h"
#include "ui/confirm_dialog_page.hpp"
#include "ui/keyboard_page.hpp"
#include "ui/page/menu_page.hpp"
#include "ui/playlist_detail_page.hpp"
#include "ui/view/empty_state_view.hpp"

using namespace input;

namespace {

constexpr const char* kEmptyHints[] = {"Y", "NEW", "B", "BACK", nullptr};

/** The id of the playlist of the cursor when Playlists closed last, or 0 for none */
long lastSelectedId = 0;

/** The rows of the playlists: the name and the count of tracks. The id of a row is the id of its playlist. */
class PlaylistMenuAdapter final : public MenuAdapter {
public:
    /** Called with the playlist of a row that the user selects */
    std::function<void(const PlaylistInfo&)> onOpen;

    /** Returns the playlist with `id`, or null when the last reload did not find it. */
    const PlaylistInfo* findPlaylist(long id) const {
        for (const PlaylistInfo& playlist : playlists) {
            if (playlist.id == id) return &playlist;
        }
        return nullptr;
    }

protected:
    std::vector<long> loadRowIds() const override {
        playlists = M3U_getPlaylists();
        std::vector<long> ids;
        ids.reserve(playlists.size());
        for (const PlaylistInfo& playlist : playlists) ids.push_back(playlist.id);
        return ids;
    }

    MenuRow loadRow(long id) const override {
        const PlaylistInfo* playlist = findPlaylist(id);
        if (!playlist) return {};
        return MenuRow{
            .id       = id,
            .label    = std::string(playlist->name) + " (" + std::to_string(playlist->track_count) + ")",
            .onSelect = [this, id] {
                if (const PlaylistInfo* selected = findPlaylist(id)) onOpen(*selected);
            },
        };
    }

private:
    mutable std::vector<PlaylistInfo> playlists;
};

class PlaylistsPageImpl final : public MenuPageImpl<PlaylistsPage> {
public:
    PlaylistsPageImpl() : MenuPageImpl("Playlists", HELP_PLAYLIST_LIST) {
        rows.onOpen = [this](const PlaylistInfo& playlist) {
            getNavigator().open(PlaylistDetailPage(playlist.id, playlist.name));
        };
        emptyState.setMessage("No playlists saved");
        emptyState.setLine("Press Y to create a playlist");
        setEmptyState(emptyState, kEmptyHints);
    }

    void onEnter() override {
        M3U_init();
        FileDb_waitBlocking(FileDb_scanPlaylists());
        start(rows);
        setSelectedRow(lastSelectedId);
    }

    void onExit() override {
        const MenuRow* row = getSelectedRow();
        lastSelectedId     = row ? row->id : 0;
    }

    /** Playlist Detail can change the count of tracks of a playlist */
    void resume() override { rows.reload(); }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (event.isSingleButton(Button::Y)) {
            createPlaylist();
            return true;
        }
        if (event.isSingleButton(Button::X)) {
            confirmDelete();
            return true;
        }
        return MenuPageImpl::onButtonEvent(event);
    }

private:
    void createPlaylist() {
        getNavigator().openForResult(KeyboardPage("Playlist name", MAX_PLAYLIST_NAME - 1), [this](const std::string& name) {
            if (name.empty()) return;
            if (M3U_create(name.c_str()) <= 0) {
                Toast_show("Already exists", TOAST_DURATION);
                return;
            }
            Toast_show("Playlist created", TOAST_DURATION);
            rows.reload();
        });
    }

    void confirmDelete() {
        const MenuRow* row = getSelectedRow();
        const PlaylistInfo* playlist = row ? rows.findPlaylist(row->id) : nullptr;
        if (!playlist) return;
        // The dialog keeps the id, thus a reload of the rows under it does not change the target
        getNavigator().openForResult(ConfirmDialogPage("Delete Playlist?", playlist->name),
                                     [this, id = playlist->id](const bool& yes) {
                                         if (!yes) return;
                                         if (M3U_delete(id)) Toast_show("Playlist deleted", TOAST_DURATION);
                                         rows.reload();
                                     });
    }

    PlaylistMenuAdapter rows;
    EmptyStateView emptyState;
};

}  // namespace

std::unique_ptr<UiPageImplBase> PlaylistsPage::createPageImpl() const {
    return std::make_unique<PlaylistsPageImpl>();
}
