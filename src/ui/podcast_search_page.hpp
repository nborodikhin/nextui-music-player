#ifndef __UI_PODCAST_SEARCH_PAGE_HPP__
#define __UI_PODCAST_SEARCH_PAGE_HPP__

#include <cstdint>
#include <memory>
#include <string>
#include <variant>

#include "ui/page/ui_page.hpp"

/**
 * Shows Top Shows charts or search results for a query, and lets the user subscribe or
 * unsubscribe.
 */
class PodcastSearchPage final : public UiPage {
public:
    enum class Mode : uint8_t { TopShows, Search };
    using Result = std::monostate;

    static PodcastSearchPage topShows() { return PodcastSearchPage(Mode::TopShows, {}); }
    static PodcastSearchPage search(std::string query) { return PodcastSearchPage(Mode::Search, std::move(query)); }

    std::unique_ptr<UiPageImplBase> createPageImpl() const override;

private:
    PodcastSearchPage(Mode mode, std::string query) : mode(mode), query(std::move(query)) {}

    Mode mode;
    std::string query;
};

#endif
