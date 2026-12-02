#include "ui/playlist_detail_page.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "music_session.h"
#include "playlist.h"
#include "playlist_m3u.h"
#include "toast.h"
#include "ui/confirm_dialog_page.hpp"
#include "ui/music_playing_page.hpp"
#include "ui/page/menu_page.hpp"
#include "ui/view/empty_state_view.hpp"
#include "ui_icons.h"

using namespace input;

namespace {

constexpr const char* kEmptyHints[] = {"B", "BACK", nullptr};

/**
 * The rows of the tracks of a playlist: the format icon and the name. An M3U file can list one file
 * two times, thus the id of a row is its position.
 */
class TrackMenuAdapter final : public MenuAdapter {
public:
    explicit TrackMenuAdapter(int playlistId) : playlistId(playlistId) {}

    /** Called with the position of a row that the user selects */
    std::function<void(int)> onPlay;

    /** Returns the tracks of the last reload. */
    const std::vector<PlaylistTrack>& getTracks() const { return tracks; }

protected:
    std::vector<long> loadRowIds() const override {
        tracks.resize(PLAYLIST_MAX_TRACKS);
        const int count = M3U_loadTracks(playlistId, tracks.data(), PLAYLIST_MAX_TRACKS);
        // A playlist with no row or a file that cannot be read shows no track
        tracks.resize(static_cast<size_t>(std::max(count, 0)));
        std::vector<long> ids;
        ids.reserve(tracks.size());
        for (size_t index = 0; index < tracks.size(); index++) ids.push_back(static_cast<long>(index));
        return ids;
    }

    MenuRow loadRow(long id) const override {
        const PlaylistTrack& track = tracks[static_cast<size_t>(id)];
        MenuRow row{
            .id       = id,
            .label    = track.name,
            .onSelect = [this, id] { onPlay(static_cast<int>(id)); },
        };
        if (Icons_isLoaded()) row.icon = Icons_getFormatIcon(track.format);
        return row;
    }

private:
    int playlistId;
    mutable std::vector<PlaylistTrack> tracks;
};

class PlaylistDetailPageImpl final : public MenuPageImpl<PlaylistDetailPage> {
public:
    PlaylistDetailPageImpl(int playlistId, const std::string& name)
        : MenuPageImpl("Playlist " + name, HELP_PLAYLIST_DETAIL), playlistId(playlistId), rows(playlistId) {
        rows.onPlay = [this](int position) { play(position); };
        emptyState.setMessage("No tracks in playlist");
        emptyState.setLine("Add tracks from the music browser");
        setEmptyState(emptyState, kEmptyHints);
        setSelectText("PLAY");
    }

    void onEnter() override { start(rows); }

    /** The playing screen and a change of the file can change the tracks */
    void resume() override { rows.reload(); }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (event.isSingleButton(Button::X)) {
            confirmRemove();
            return true;
        }
        return MenuPageImpl::onButtonEvent(event);
    }

private:
    /** Plays the tracks from `position`. When no track starts, the page stays. */
    void play(int position) {
        const std::vector<PlaylistTrack>& tracks = rows.getTracks();
        if (!MusicSession_startPlaylist(tracks.data(), static_cast<int>(tracks.size()), position, playlistId)) return;
        // B and the end of the queue both show the tracks again, thus the result does not matter
        getNavigator().open(MusicPlayingPage{});
    }

    void confirmRemove() {
        const MenuRow* row = getSelectedRow();
        if (!row) return;
        const PlaylistTrack& track = rows.getTracks()[static_cast<size_t>(row->id)];
        // The dialog keeps the file id, thus a reload of the rows under it does not change the target
        getNavigator().openForResult(ConfirmDialogPage("Remove Track?", track.name),
                                     [this, fileId = track.file_id](const bool& yes) {
                                         if (!yes) return;
                                         if (M3U_removeTrack(playlistId, fileId)) {
                                             Toast_show("Track removed", TOAST_DURATION);
                                         }
                                         rows.reload();
                                     });
    }

    int playlistId;
    TrackMenuAdapter rows;
    EmptyStateView emptyState;
};

}  // namespace

std::unique_ptr<UiPageImplBase> PlaylistDetailPage::createPageImpl() const {
    return std::make_unique<PlaylistDetailPageImpl>(playlistId, name);
}
