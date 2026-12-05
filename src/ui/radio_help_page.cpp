#include "ui/radio_help_page.hpp"

#include <memory>

#include "ui/view/dialog_view.hpp"
#include "ui/view/multiline_text_view.hpp"
#include "ui/view/spanned_text.hpp"
#include "ui_fonts.h"
#include "ui_theme.h"

// The NextUI headers declare C functions and have no guard of their own
extern "C" {
#include "defines.h"
#include "api.h"
}

using namespace input;

namespace {

SpannedText buildHelpText() {
    const SpanStyle secondary = {.role = THEME_ROLE_SECONDARY};
    const SpanStyle note      = {.role = THEME_ROLE_SECONDARY, .size = -1};
    return SpannedText()
        .addLine("To add custom radio stations:")
        .br()
        .addLine("1. Create or edit the file:")
        .addLine("   /.userdata/shared/music-player/radio/stations.txt")
        .br()
        .addLine("2. Add one station per line:")
        .addLine("   Name|URL|Genre|Slogan")
        .br()
        .addLine("Example:", secondary)
        .addLine("   My Radio|http://example.com/stream|Music|Slogan")
        .br()
        .addLine("Notes:", secondary)
        .addLine("- MP3, AAC, and M3U8 formats supported", note)
        .addLine("- Maximum 32 stations", note)
        .addLine("- Slogan is optional (shown when no song info)", note)
        .br()
        .add("Find more stations at: fmstream.org");
}

/**
 * The buttons that close Radio Help when pressed. START closes it on a short press or a long
 * press, thus START with a volume button does not close it. The D-pad scrolls it.
 */
constexpr uint32_t kHelpCloseButtons = getButtonBit(Button::A) | getButtonBit(Button::B) | getButtonBit(Button::X) |
                                       getButtonBit(Button::Y) | getButtonBit(Button::Select) |
                                       getButtonBit(Button::L1) | getButtonBit(Button::R1) |
                                       getButtonBit(Button::Menu);

class RadioHelpPageImpl final : public UiPageImpl<RadioHelpPage> {
public:
    RadioHelpPageImpl()
        : UiPageImpl(PageKind::Dialog),
          dialog(SCALE1(300), DialogView::Alignment::Left, Fonts_getMedium(), Fonts_getSmall()),
          content(Fonts_getSmall()) {
        dialog.setTitle("How to Add Stations");
        content.setText(buildHelpText());
        dialog.setContent(&content);
        dialog.setHint("Press any button to close");
    }

    std::span<const ButtonRequest> getButtonRequests() const override { return DialogView::getButtonRequests(); }

    void layout(UiLayoutContext& context) override { context.layoutChild(dialog, context.getMaxRect()); }

    bool onRawEvent(const RawEvent& event) override {
        if (const auto* typedEvent = std::get_if<event::ButtonPressed>(&event.kind)) {
            if (getButtonBit(typedEvent->button) & kHelpCloseButtons) close();
        }
        // A media key goes on to the earphone buttons of the global handler
        return isButtonEvent(event);
    }

    bool onButtonEvent(const ButtonEvent& event) override {
        if (dialog.handleButton(event)) return true;
        if (event.isSingleButton(Button::Start)) close();
        return true;
    }

private:
    DialogView dialog;
    MultilineTextView content;
};

}  // namespace

std::unique_ptr<UiPageImplBase> RadioHelpPage::createPageImpl() const {
    return std::make_unique<RadioHelpPageImpl>();
}
