#ifndef __UI_PODCAST_EPISODES_PAGE_HPP__
#define __UI_PODCAST_EPISODES_PAGE_HPP__

#include <memory>
#include <variant>

#include "ui/page/ui_page.hpp"

class PodcastEpisodesPage final : public UiPage {
public:
    using Result = std::monostate;

    explicit PodcastEpisodesPage(int feedIndex) : feedIndex(feedIndex) {}
    std::unique_ptr<UiPageImplBase> createPageImpl() const override;

private:
    int feedIndex;
};

#endif
