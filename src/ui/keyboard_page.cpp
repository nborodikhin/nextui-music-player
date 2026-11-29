#include "ui/keyboard_page.hpp"

#include <cstdlib>

#include "keyboard.h"
#include "module_common.h"
#include "ui/page/legacy_module_page.hpp"

namespace {

class KeyboardPageImpl final : public LegacyModulePageImpl<KeyboardPage> {
public:
    KeyboardPageImpl(std::string prompt, size_t maxBytes, std::string initial)
        : prompt(std::move(prompt)), maxBytes(maxBytes), initial(std::move(initial)) {}

protected:
    ModuleExitReason runModule(DisplayContext*) override {
        char* text = Keyboard_openWithInitial(prompt.c_str(), maxBytes,
                                              initial.empty() ? nullptr : initial.c_str());
        if (text) {
            result = text;
            std::free(text);
        } else {
            result.clear();
        }
        return ModuleCommon_isQuitRequested() ? MODULE_EXIT_QUIT : MODULE_EXIT_TO_MENU;
    }

    std::string getModuleResult() override { return result; }

private:
    std::string prompt;
    size_t maxBytes;
    std::string initial;
    std::string result;
};

}  // namespace

std::unique_ptr<UiPageImplBase> KeyboardPage::createPageImpl() const {
    return std::make_unique<KeyboardPageImpl>(prompt, maxBytes, initial);
}
