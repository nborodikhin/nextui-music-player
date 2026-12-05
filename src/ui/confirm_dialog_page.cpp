#include "ui/confirm_dialog_page.hpp"

#include "ui/view/dialog_view.hpp"
#include "ui/view/multiline_text_view.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

using namespace input;

namespace {

class ConfirmDialogPageImpl final : public UiPageImpl<ConfirmDialogPage> {
public:
    ConfirmDialogPageImpl(const std::string& title, const std::string& message)
        : UiPageImpl(PageKind::Dialog),
          dialog(SCALE1(280), DialogView::Alignment::Center, Fonts_getMedium(), Fonts_getSmall()),
          messageView(Fonts_getSmall()) {
        dialog.setTitle(title);
        if (!message.empty()) {
            messageView.setText(SpannedText().add(message, {.role = THEME_ROLE_SECONDARY}));
            messageView.setCentered(true);
            dialog.setContent(&messageView);
        }
        dialog.setHint("A: Yes   B: No");
    }

    std::span<const ButtonRequest> getButtonRequests() const override { return DialogView::getButtonRequests(); }

    void layout(UiLayoutContext& context) override { context.layoutChild(dialog, context.getMaxRect()); }

    bool onRawEvent(const RawEvent& event) override {
        // A media key goes on to the earphone buttons of the global handler
        return isButtonEvent(event);
    }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (dialog.handleButton(event)) return true;
        if (event.isSingleButton(Button::A)) finish(true);
        if (event.isSingleButton(Button::B)) close();
        return true;
    }

private:
    DialogView dialog;
    MultilineTextView messageView;
};

}  // namespace

std::unique_ptr<UiPageImplBase> ConfirmDialogPage::createPageImpl() const {
    return std::make_unique<ConfirmDialogPageImpl>(title, message);
}
