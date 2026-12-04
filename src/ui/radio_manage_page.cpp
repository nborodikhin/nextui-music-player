#include "ui/radio_manage_page.hpp"

#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "radio.h"
#include "ui/page/menu_page.hpp"
#include "ui/radio_country_stations_page.hpp"
#include "ui/radio_help_page.hpp"

using namespace input;

namespace {

/** The curated countries: the country name, and the count of stations at the right edge. */
class CountryMenuAdapter final : public MenuAdapter {
public:
    /** Called with the code and the name of a country that the user selects */
    std::function<void(const std::string&, const std::string&)> onOpen;

protected:
    std::vector<long> loadRowIds() const override {
        const int count = Radio_getCuratedCountryCount();
        std::vector<long> ids;
        ids.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; i++) ids.push_back(i);
        return ids;
    }

    MenuRow loadRow(long id) const override {
        const int count                 = Radio_getCuratedCountryCount();
        const CuratedCountry* countries = Radio_getCuratedCountries();
        const int index                 = static_cast<int>(id);
        if (!countries || index < 0 || index >= count) return {};
        const CuratedCountry& country   = countries[index];
        const int stationCount          = Radio_getCuratedStationCount(country.code);
        char countText[32];
        std::snprintf(countText, sizeof(countText), "%d stations", stationCount);
        return MenuRow{
            .id            = id,
            .label         = country.name,
            .secondaryText = countText,
            .onSelect      = [this, code = std::string(country.code), name = std::string(country.name)] {
                onOpen(code, name);
            },
        };
    }
};

class RadioManagePageImpl final : public MenuPageImpl<RadioManagePage> {
public:
    RadioManagePageImpl() : MenuPageImpl("Manage Stations", HELP_RADIO_MANAGE) {
        setSelectText("SELECT");
        rows.onOpen = [this](const std::string& code, const std::string& name) {
            getNavigator().open(RadioCountryStationsPage{code, name});
        };
    }

    void onEnter() override { start(rows); }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (event.isSingleButton(Button::Y)) {
            getNavigator().open(RadioHelpPage{});
            return true;
        }
        return MenuPageImpl::onButtonEvent(event);
    }

private:
    CountryMenuAdapter rows;
};

}  // namespace

std::unique_ptr<UiPageImplBase> RadioManagePage::createPageImpl() const {
    return std::make_unique<RadioManagePageImpl>();
}
