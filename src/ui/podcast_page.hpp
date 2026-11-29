#ifndef __UI_PODCAST_PAGE_HPP__
#define __UI_PODCAST_PAGE_HPP__

#include <memory>
#include <variant>

#include "ui/page/ui_page.hpp"

/**
 * The home screen of Podcasts: Continue Listening, Subscriptions, and Downloads. Opens on the
 * playing screen while a podcast plays in the background.
 */
class PodcastPage final : public UiPage {
public:
    using Result = std::monostate;
    std::unique_ptr<UiPageImplBase> createPageImpl() const override;
};

#endif
