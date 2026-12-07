#include "ui/keyboard_page.hpp"

#include <array>
#include <optional>
#include <variant>

#include "help_screen.h"
#include "keyboard.h"
#include "ui/page/screen_page.hpp"
#include "ui/view/surface_view.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"

extern "C" {
#include "defines.h"
#include "api.h"
#include "config.h"
}

using namespace input;

namespace {

constexpr uint32_t kHoldMs         = 250;
constexpr int kSpecialKeyMixPct    = 20;

constexpr std::array<ButtonRequest, 10> kButtonRequests = {
    request::Repeat{Button::DpadUp},
    request::Repeat{Button::DpadDown},
    request::Repeat{Button::DpadLeft},
    request::Repeat{Button::DpadRight},
    request::Repeat{Button::AnalogUp},
    request::Repeat{Button::AnalogDown},
    request::Repeat{Button::AnalogLeft},
    request::Repeat{Button::AnalogRight},
    request::Repeat{Button::A},
    request::Repeat{Button::B},
};

constexpr const char* kLeftHints[]        = {"START", "CONTROLS", nullptr};
constexpr const char* kRightHintsDelete[] = {"B", "DELETE", "A", "TYPE", "SELECT", "DONE", nullptr};
constexpr const char* kRightHintsCancel[] = {"B", "CANCEL", "A", "TYPE", "SELECT", "DONE", nullptr};

TTF_Font* openKeyboardFont(int pixels, void*) { return Fonts_open(pixels); }

std::optional<Button> getPressedButton(const ButtonEvent& event) {
    if (const auto* typedEvent = std::get_if<event::ShortPress>(&event.kind)) return typedEvent->button;
    if (const auto* typedEvent = std::get_if<event::Repeat>(&event.kind)) return typedEvent->button;
    return std::nullopt;
}

class KeyboardPageImpl final : public ScreenPageImpl<KeyboardPage> {
public:
    KeyboardPageImpl(const std::string& prompt, size_t maxBytes, std::string initial)
        : ScreenPageImpl(prompt), maxBytes(maxBytes), initial(std::move(initial)) {}

    ~KeyboardPageImpl() override {
        Keyboard_destroy(state);
        state = nullptr;
    }

    std::span<const ButtonRequest> getButtonRequests() const override { return kButtonRequests; }
    HelpId getHelpId() const override { return HELP_KEYBOARD; }

    void onEnter() override {
        state = Keyboard_create(maxBytes, initial.empty() ? nullptr : initial.c_str());
        if (!state) {
            close();
            return;
        }
        state->open_font = openKeyboardFont;
        applyTheme();

        surfaceView.setOnDraw([this](SDL_Surface* surface) {
            if (state) Keyboard_render(state, surface);
        });
        getScreenView().setContent(&surfaceView, ContentMargins::None);
        updateButtonHints();
        getScreenView().start();
    }

    void onExit() override {
        Keyboard_destroy(state);
        state = nullptr;
    }

    void pause() override {
        clearHeldState();
        if (state && Keyboard_handleAction(state, KEYBOARD_ACTION_KEY_CANCEL) ==
                         KEYBOARD_ACTION_HANDLED) {
            surfaceView.invalidate();
        }
    }

    void resume() override {
        applyTheme();
        surfaceView.invalidate();
    }

    bool onRawEvent(const RawEvent& event) override {
        if (!state) return false;

        if (const auto* typedEvent = std::get_if<event::ButtonPressed>(&event.kind)) {
            switch (typedEvent->button) {
                case Button::A:
                    aHeld           = true;
                    aHeldSince      = event.time;
                    aHoldSent       = false;
                    aReleasePending = false;
                    dispatchAction(KEYBOARD_ACTION_KEY_PRESS);
                    break;
                case Button::B:      bHeld = true; break;
                case Button::X:
                    xHeld      = true;
                    xHeldSince = event.time;
                    xConsumed  = false;
                    break;
                case Button::Y:      yHeld = true; break;
                case Button::Select: selectHeld = true; break;
                case Button::DpadUp:
                case Button::DpadDown:
                case Button::DpadLeft:
                case Button::DpadRight:
                case Button::AnalogUp:
                case Button::AnalogDown:
                case Button::AnalogLeft:
                case Button::AnalogRight:
                    if (aHeld) dispatchAction(KEYBOARD_ACTION_CANCEL_HELD_KEY);
                    break;
                default: break;
            }
        } else if (const auto* typedEvent = std::get_if<event::ButtonReleased>(&event.kind)) {
            switch (typedEvent->button) {
                case Button::A:
                    if (aHeld) {
                        if (!aHoldSent && event.time - aHeldSince >= kHoldMs) {
                            aHoldSent = true;
                            dispatchAction(KEYBOARD_ACTION_KEY_HOLD);
                        }
                        aHeld           = false;
                        aReleasePending = true;
                    }
                    break;
                case Button::B: bHeld = false; break;
                case Button::X:
                    if (xHeld) {
                        xHeld = false;
                        if (!xConsumed) {
                            xConsumed = true;
                            dispatchAction((event.time - xHeldSince >= kHoldMs) ? KEYBOARD_ACTION_CAPS
                                                                                : KEYBOARD_ACTION_SHIFT);
                        }
                    }
                    break;
                case Button::Y:      yHeld = false; break;
                case Button::Select: selectHeld = false; break;
                default:             break;
            }
        } else if (std::get_if<event::ButtonCancel>(&event.kind) ||
                   std::get_if<event::ButtonReset>(&event.kind)) {
            clearHeldState();
            dispatchAction(KEYBOARD_ACTION_KEY_CANCEL);
        }

        return false;
    }

    void onTick() override {
        if (!state) return;

        const uint32_t nowMs = getContext().getElapsedTime();
        if (aReleasePending) {
            aReleasePending = false;
            dispatchAction(KEYBOARD_ACTION_KEY_RELEASE);
        } else if (aHeld && !aHoldSent && nowMs - aHeldSince >= kHoldMs) {
            aHoldSent = true;
            dispatchAction(KEYBOARD_ACTION_KEY_HOLD);
        }

        if (xHeld && !xConsumed && nowMs - xHeldSince >= kHoldMs) {
            xConsumed = true;
            dispatchAction(KEYBOARD_ACTION_CAPS);
        }
    }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (!state) return false;

        if (aReleasePending &&
            !(std::holds_alternative<event::Repeat>(event.kind) && event.isSingleButton(Button::A))) {
            aReleasePending = false;
            dispatchAction(KEYBOARD_ACTION_KEY_RELEASE);
            if (!state || state->done) return true;
        }

        if (const std::optional<Button> button = getPressedButton(event)) {
            const bool anyActionHeld = aHeld || bHeld || xHeld || yHeld || selectHeld;
            switch (*button) {
                case Button::DpadUp:
                case Button::AnalogUp:
                    if (!anyActionHeld || aHeld) dispatchAction(KEYBOARD_ACTION_MOVE_UP);
                    return true;
                case Button::DpadDown:
                case Button::AnalogDown:
                    if (!anyActionHeld || aHeld) dispatchAction(KEYBOARD_ACTION_MOVE_DOWN);
                    return true;
                case Button::DpadLeft:
                case Button::AnalogLeft:
                    if (!anyActionHeld || aHeld) dispatchAction(KEYBOARD_ACTION_MOVE_LEFT);
                    return true;
                case Button::DpadRight:
                case Button::AnalogRight:
                    if (!anyActionHeld || aHeld) dispatchAction(KEYBOARD_ACTION_MOVE_RIGHT);
                    return true;
                case Button::A:
                    if (std::holds_alternative<event::Repeat>(event.kind)) {
                        dispatchAction(KEYBOARD_ACTION_KEY_REPEAT);
                        return true;
                    }
                    return false;
                case Button::B:
                    if (!aHeld) {
                        dispatchAction(std::holds_alternative<event::Repeat>(event.kind)
                                           ? KEYBOARD_ACTION_BACKSPACE
                                           : KEYBOARD_ACTION_BACK);
                    }
                    return true;
                case Button::Y:
                    if (!aHeld && std::holds_alternative<event::ShortPress>(event.kind)) {
                        dispatchAction(KEYBOARD_ACTION_NEXT_LAYOUT);
                    }
                    return true;
                case Button::Select:
                    if (!aHeld && std::holds_alternative<event::ShortPress>(event.kind)) {
                        dispatchAction(KEYBOARD_ACTION_CONFIRM);
                    }
                    return true;
                default: break;
            }
        }
        return false;
    }

private:
    void applyTheme() {
        if (!state) return;
        const SDL_Color regularBg    = uintToColour(CFG_getColor(COLOR_ACCENT2));
        const SDL_Color selectedBg   = uintToColour(CFG_getColor(COLOR_MAIN));
        const SDL_Color specialBg    = Theme_mix(regularBg, selectedBg, kSpecialKeyMixPct);
        const SDL_Color text         = uintToColour(CFG_getColor(COLOR_LIST_TEXT));
        const SDL_Color selectedText = uintToColour(CFG_getColor(COLOR_LIST_TEXT_SELECTED));

        state->key_bg            = regularBg;
        state->special_key_bg    = specialBg;
        state->selected_key_bg   = selectedBg;
        state->key_text          = text;
        state->selected_key_text = selectedText;
        state->input_bg          = selectedBg;
        state->input_text        = selectedText;
    }

    bool isTextEmpty() const {
        return !state || state->text[0] == '\0';
    }

    void updateButtonHints() {
        if (!state) return;
        const char* const* rightHints = isTextEmpty() ? kRightHintsCancel : kRightHintsDelete;
        getScreenView().getButtonHintsView().setHints(kLeftHints, rightHints);
    }

    void clearHeldState() {
        aHeld           = false;
        aHoldSent       = false;
        aReleasePending = false;
        bHeld           = false;
        xHeld           = false;
        xConsumed       = false;
        yHeld           = false;
        selectHeld      = false;
    }

    void dispatchAction(KeyboardAction action) {
        if (!state) return;
        const bool wasEmpty = isTextEmpty();
        const KeyboardActionResult actionResult = Keyboard_handleAction(state, action);
        if (actionResult == KEYBOARD_ACTION_HANDLED) {
            surfaceView.invalidate();
        }
        if (isTextEmpty() != wasEmpty) {
            updateButtonHints();
        }
        if (actionResult == KEYBOARD_ACTION_ENTER) {
            if (state->text[0] != '\0') {
                finish(state->text);
            } else {
                close();
            }
        } else if (actionResult == KEYBOARD_ACTION_CANCEL) {
            close();
        }
    }

    size_t maxBytes;
    std::string initial;
    KeyboardState* state = nullptr;
    SurfaceView surfaceView;

    bool aHeld           = false;
    uint32_t aHeldSince  = 0;
    bool aHoldSent       = false;
    bool aReleasePending = false;
    bool bHeld           = false;
    bool xHeld           = false;
    uint32_t xHeldSince  = 0;
    bool xConsumed       = false;
    bool yHeld           = false;
    bool selectHeld      = false;
};

}  // namespace

std::unique_ptr<UiPageImplBase> KeyboardPage::createPageImpl() const {
    return std::make_unique<KeyboardPageImpl>(prompt, maxBytes, initial);
}
