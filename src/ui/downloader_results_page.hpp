#ifndef __UI_DOWNLOADER_RESULTS_PAGE_HPP__
#define __UI_DOWNLOADER_RESULTS_PAGE_HPP__

#include <memory>
#include <string>
#include <variant>

#include "ui/page/ui_page.hpp"

/** Searches for a query and shows the results. A adds the selected result to the download queue. */
class DownloaderResultsPage final : public UiPage {
public:
    using Result = std::monostate;

    explicit DownloaderResultsPage(std::string query) : query(std::move(query)) {}

    std::unique_ptr<UiPageImplBase> createPageImpl() const override;

private:
    std::string query;
};

#endif
