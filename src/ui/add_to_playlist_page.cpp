#include "ui/add_to_playlist_page.hpp"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "playlist.h"
#include "playlist_m3u.h"
#include "toast.h"
#include "ui/keyboard_page.hpp"
#include "ui/page/list_page_controller.hpp"
#include "ui/view/list_adapter.hpp"
#include "ui/view/list_dialog_view.hpp"
#include "ui/view/list_row_view.hpp"
#include "ui_fonts.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

using namespace input;

namespace {

/** The count of files that one folder adds to a playlist, at most */
constexpr int kMaxFolderFiles = 1000;

/** The id of the row "+ New Playlist". The other rows have the ids of their playlists. */
constexpr long kNewPlaylistId = -1;

/** The rows of the dialog: "+ New Playlist", then each playlist with its count of tracks. */
class PlaylistChoiceAdapter final : public ListAdapter {
public:
    explicit PlaylistChoiceAdapter(const std::vector<PlaylistInfo>& playlists) : playlists(playlists) {}

    /** Returns the playlist of the row at `index`, or null for "+ New Playlist". */
    const PlaylistInfo* getPlaylist(int index) const {
        return index > 0 ? &playlists[static_cast<size_t>(index - 1)] : nullptr;
    }

    int getCount() const override { return static_cast<int>(playlists.size()) + 1; }

    long getItemId(int index) const override {
        const PlaylistInfo* playlist = getPlaylist(index);
        return playlist ? playlist->id : kNewPlaylistId;
    }

    std::shared_ptr<ListItemView> getView(int index) override {
        auto row                     = std::make_shared<ListRowView>(Fonts_getMedium());
        const PlaylistInfo* playlist = getPlaylist(index);
        row->setText(playlist ? std::string(playlist->name) + " (" + std::to_string(playlist->track_count) + ")"
                              : "+ New Playlist");
        return row;
    }

private:
    const std::vector<PlaylistInfo>& playlists;
};

class AddToPlaylistPageImpl final : public UiPageImpl<AddToPlaylistPage>, private ListPageListener {
public:
    AddToPlaylistPageImpl(int id, bool isFolder) : UiPageImpl(PageKind::Dialog), id(id), isFolder(isFolder) {}

    std::span<const ButtonRequest> getButtonRequests() const override {
        return ListPageController::getButtonRequests();
    }

    void onEnter() override {
        if (!collectFiles()) {
            // A folder with no audio opens nothing, and the close comes before the first layout
            close();
            return;
        }
        M3U_init();
        playlists = M3U_getPlaylists();
        char title[64];
        snprintf(title, sizeof(title), "Add to Playlist: (%zu %s)", fileIds.size(), fileIds.size() == 1 ? "file" : "files");
        view.setTitle(title);
        view.setHint("A: Select   B: Cancel");
        view.setAdapter(rows);
        list.notifyDataChanged();
        list.start();
    }

    void layout(UiLayoutContext& context) override { context.layoutChild(view, context.getMaxRect()); }

    bool onRawEvent(const RawEvent& event) override {
        // A media key goes on to the earphone buttons of the global handler
        return isButtonEvent(event);
    }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (list.onButtonEvent(event)) return true;
        if (event.isSingleButton(Button::A)) {
            selectRow();
        } else if (event.isSingleButton(Button::B)) {
            close();
        }
        // START and each other button reach no other handler
        return true;
    }

private:
    /** Collects the ids of the files to add. Returns: false when there is no file */
    bool collectFiles() {
        if (!isFolder) {
            if (id > 0) fileIds.push_back(id);
            return !fileIds.empty();
        }
        PlaylistTrack* tracks = nullptr;
        const int count       = Playlist_collectDirectory(id, kMaxFolderFiles, &tracks);
        for (int index = 0; index < count; index++) fileIds.push_back(tracks[index].file_id);
        free(tracks);
        return !fileIds.empty();
    }

    void selectRow() {
        const int index = list.getSelectedIndex();
        if (index < 0) return;
        if (const PlaylistInfo* playlist = rows.getPlaylist(index)) {
            addFiles(playlist->id, playlist->name);
            return;
        }
        getNavigator().openForResult(KeyboardPage("Playlist name", MAX_PLAYLIST_NAME - 1),
                                     [this](const std::string& name) { createPlaylist(name); });
    }

    /** Creates the playlist `name` and adds the files to it. A cancel or a name that exists keeps the dialog. */
    void createPlaylist(const std::string& name) {
        if (name.empty()) return;
        const int playlistId = M3U_create(name.c_str());
        PlaylistInfo* info   = playlistId > 0 ? M3U_getInfo(playlistId) : nullptr;
        if (!info) {
            Toast_show("Already exists", TOAST_DURATION);
            return;
        }
        const std::string createdName = info->name;
        free(info);
        addFiles(playlistId, createdName);
    }

    /** Adds the files to the playlist, shows the toast of the result, and closes the dialog. */
    void addFiles(int playlistId, const std::string& name) {
        const int added = M3U_addTracks(playlistId, fileIds.data(), static_cast<int>(fileIds.size()));
        char message[192];
        snprintf(message, sizeof(message), "Added %d/%zu files to %s", added, fileIds.size(), name.c_str());
        Toast_show(message, TOAST_DURATION);
        close();
    }

    int id;
    bool isFolder;
    std::vector<int> fileIds;
    std::vector<PlaylistInfo> playlists;
    PlaylistChoiceAdapter rows{playlists};
    ListDialogView view{SCALE1(260)};
    ListPageController list{view, getScheduler(), *this};
};

}  // namespace

std::unique_ptr<UiPageImplBase> AddToPlaylistPage::createPageImpl() const {
    return std::make_unique<AddToPlaylistPageImpl>(id, isFolder);
}
