#include "ui/podcast_playing_page.hpp"

#include "module_podcast.h"
#include "ui/page/legacy_module_page.hpp"

namespace {

class PodcastPlayingPageImpl final : public LegacyModulePageImpl<PodcastPlayingPage> {
protected:
    ModuleExitReason runModule(DisplayContext* display) override {
        return PodcastModule_runPlaying(display);
    }
};

}  // namespace

std::unique_ptr<UiPageImplBase> PodcastPlayingPage::createPageImpl() const {
    return std::make_unique<PodcastPlayingPageImpl>();
}
