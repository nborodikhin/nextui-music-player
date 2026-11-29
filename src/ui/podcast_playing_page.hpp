#ifndef __UI_PODCAST_PLAYING_PAGE_HPP__
#define __UI_PODCAST_PLAYING_PAGE_HPP__

#include <memory>
#include <variant>

#include "ui/page/ui_page.hpp"

/**
 * Runs the legacy playing screen of Podcasts. Plays `episodeIndex` of `feedIndex`, or resumes
 * the active background podcast when `feedIndex` is negative.
 */
class PodcastPlayingPage final : public UiPage {
public:
    using Result = std::monostate;

    explicit PodcastPlayingPage(int feedIndex = -1, int episodeIndex = -1, bool seeking = false)
        : feedIndex(feedIndex), episodeIndex(episodeIndex), seeking(seeking) {}

    std::unique_ptr<UiPageImplBase> createPageImpl() const override;

private:
    int feedIndex;
    int episodeIndex;
    bool seeking;
};

#endif
