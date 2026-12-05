#include "ui/radio_country_stations_page.hpp"

#include <strings.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "radio.h"
#include "toast.h"
#include "ui/confirm_dialog_page.hpp"
#include "ui/page/menu_page.hpp"
#include "ui/radio_help_page.hpp"
#include "ui_icons.h"

using namespace input;

namespace {

/**
 * The curated stations of one country, sorted by name. Each row shows the station name, its
 * genre at the right edge, and a checkmark icon when the station is in the saved list.
 */
class CountryStationMenuAdapter final : public MenuAdapter {
public:
    explicit CountryStationMenuAdapter(std::string countryCode) : countryCode(std::move(countryCode)) {}

    /** Called with the index of a row that the user selects */
    std::function<void(int)> onToggle;

    const CuratedStation& getStation(int index) const { return stations[static_cast<size_t>(index)]; }

protected:
    std::vector<long> loadRowIds() const override {
        if (stations.empty()) {
            int count                    = 0;
            const CuratedStation* source = Radio_getCuratedStations(countryCode.c_str(), &count);
            if (source && count > 0) {
                stations.assign(source, source + count);
                std::stable_sort(stations.begin(), stations.end(),
                                 [](const CuratedStation& a, const CuratedStation& b) {
                                     return strcasecmp(a.name, b.name) < 0;
                                 });
            }
        }
        std::vector<long> ids;
        ids.reserve(stations.size());
        for (size_t i = 0; i < stations.size(); i++) ids.push_back(static_cast<long>(i));
        return ids;
    }

    MenuRow loadRow(long id) const override {
        const CuratedStation& station = getStation(static_cast<int>(id));
        const bool added              = Radio_stationExists(station.url);
        return MenuRow{
            .id            = id,
            .label         = station.name,
            .secondaryText = station.genre,
            .onSelect      = [this, index = static_cast<int>(id)] { onToggle(index); },
            .icon          = (added && Icons_isLoaded()) ? ICON_COMPLETE : ICON_NONE,
            .selectText    = added ? "REMOVE" : "ADD",
        };
    }

private:
    std::string countryCode;
    mutable std::vector<CuratedStation> stations;
};

class RadioCountryStationsPageImpl final : public MenuPageImpl<RadioCountryStationsPage> {
public:
    RadioCountryStationsPageImpl(const std::string& countryCode, const std::string& countryName)
        : MenuPageImpl(countryName, HELP_RADIO_BROWSE), rows(countryCode) {
        rows.onToggle = [this](int index) { toggleStation(index); };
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
    void toggleStation(int index) {
        const CuratedStation& station = rows.getStation(index);
        const long rowId              = static_cast<long>(index);
        if (Radio_stationExists(station.url)) {
            getNavigator().openForResult(ConfirmDialogPage("Remove Station?", station.name),
                                         [this, rowId, url = std::string(station.url)](const bool& yes) {
                                             if (!yes) return;
                                             if (Radio_removeStationByUrl(url.c_str())) {
                                                 Radio_saveStations();
                                                 Toast_show("Removed", TOAST_DURATION);
                                             }
                                             rows.reload(rowId);
                                         });
            return;
        }
        if (Radio_addStation(station.name, station.url, station.genre, station.slogan) >= 0) {
            Radio_saveStations();
            char message[128];
            std::snprintf(message, sizeof(message), "Added: %s", station.name);
            Toast_show(message, TOAST_DURATION);
            rows.reload(rowId);
        } else {
            Toast_show("Maximum 32 stations reached", TOAST_DURATION);
        }
    }

    CountryStationMenuAdapter rows;
};

}  // namespace

RadioCountryStationsPage::RadioCountryStationsPage(std::string countryCode, std::string countryName)
    : countryCode(std::move(countryCode)), countryName(std::move(countryName)) {}

std::unique_ptr<UiPageImplBase> RadioCountryStationsPage::createPageImpl() const {
    return std::make_unique<RadioCountryStationsPageImpl>(countryCode, countryName);
}
