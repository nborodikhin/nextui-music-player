#ifndef __UI_PODCAST_MANAGE_PAGE_HPP__
#define __UI_PODCAST_MANAGE_PAGE_HPP__

#include <memory>
#include <variant>

#include "ui/page/ui_page.hpp"

/** The Manage Podcasts menu with Search and Top Shows. */
class PodcastManagePage final : public UiPage {
public:
    using Result = std::monostate;
    std::unique_ptr<UiPageImplBase> createPageImpl() const override;
};

#endif
