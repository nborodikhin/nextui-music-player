#ifndef __UI_KEYBOARD_PAGE_HPP__
#define __UI_KEYBOARD_PAGE_HPP__

#include <cstddef>
#include <memory>
#include <string>

#include "ui/page/ui_page.hpp"

/**
 * Runs the on-screen keyboard and closes with the confirmed text, or an empty string on cancel.
 */
class KeyboardPage final : public UiPage {
public:
    using Result = std::string;

    KeyboardPage(std::string prompt, size_t maxBytes, std::string initial = {})
        : prompt(std::move(prompt)), maxBytes(maxBytes), initial(std::move(initial)) {}

    std::unique_ptr<UiPageImplBase> createPageImpl() const override;

private:
    std::string prompt;
    size_t maxBytes;
    std::string initial;
};

#endif
