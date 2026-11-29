#ifndef __UI_PODCAST_DOWNLOADS_PAGE_HPP__
#define __UI_PODCAST_DOWNLOADS_PAGE_HPP__

#include <memory>
#include <variant>

#include "ui/page/ui_page.hpp"

/** Shows the podcast episode download queue and lets the user cancel or remove items. */
class PodcastDownloadsPage final : public UiPage {
public:
    using Result = std::monostate;
    std::unique_ptr<UiPageImplBase> createPageImpl() const override;
};

#endif
