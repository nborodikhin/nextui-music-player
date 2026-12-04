#ifndef __UI_RADIO_COUNTRY_STATIONS_PAGE_HPP__
#define __UI_RADIO_COUNTRY_STATIONS_PAGE_HPP__

#include <memory>
#include <string>
#include <variant>

#include "ui/page/ui_page.hpp"

class RadioCountryStationsPage final : public UiPage {
public:
    using Result = std::monostate;

    /** Shows the curated stations of the country with `countryCode` and the title `countryName`. */
    RadioCountryStationsPage(std::string countryCode, std::string countryName);

    std::unique_ptr<UiPageImplBase> createPageImpl() const override;

private:
    std::string countryCode;
    std::string countryName;
};

#endif
