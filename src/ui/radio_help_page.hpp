#ifndef __UI_RADIO_HELP_PAGE_HPP__
#define __UI_RADIO_HELP_PAGE_HPP__

#include <memory>
#include <variant>

#include "ui/page/ui_page.hpp"

/** A dialog that explains how to add custom stations to stations.txt. */
class RadioHelpPage final : public UiPage {
public:
    using Result = std::monostate;

    std::unique_ptr<UiPageImplBase> createPageImpl() const override;
};

#endif
