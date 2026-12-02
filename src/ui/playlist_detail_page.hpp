#ifndef __UI_PLAYLIST_DETAIL_PAGE_HPP__
#define __UI_PLAYLIST_DETAIL_PAGE_HPP__

#include <memory>
#include <string>
#include <variant>

#include "ui/page/ui_page.hpp"

class PlaylistDetailPage final : public UiPage {
public:
    using Result = std::monostate;

    /** Pass the name of the playlist in `name`, for the title. */
    PlaylistDetailPage(int playlistId, std::string name) : playlistId(playlistId), name(std::move(name)) {}

    std::unique_ptr<UiPageImplBase> createPageImpl() const override;

private:
    int playlistId;
    std::string name;
};

#endif
