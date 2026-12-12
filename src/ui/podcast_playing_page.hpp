#ifndef __UI_PODCAST_PLAYING_PAGE_HPP__
#define __UI_PODCAST_PLAYING_PAGE_HPP__

#include <memory>
#include <variant>

#include "ui/page/ui_page.hpp"

/**
 * Runs the legacy playing screen of the episode that the podcast session plays.
 */
class PodcastPlayingPage final : public UiPage {
public:
    using Result = std::monostate;

    std::unique_ptr<UiPageImplBase> createPageImpl() const override;
};

#endif
