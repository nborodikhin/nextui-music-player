#include "ui/podcast_playing_page.hpp"

#include "module_podcast.h"
#include "ui/page/legacy_module_page.hpp"

namespace {

class PodcastPlayingPageImpl final : public LegacyModulePageImpl<PodcastPlayingPage> {
public:
    PodcastPlayingPageImpl(int feedIndex, int episodeIndex, bool seeking)
        : feedIndex(feedIndex), episodeIndex(episodeIndex), seeking(seeking) {}

protected:
    ModuleExitReason runModule(DisplayContext* display) override {
        return PodcastModule_runPlaying(display, feedIndex, episodeIndex, seeking);
    }

private:
    int feedIndex;
    int episodeIndex;
    bool seeking;
};

}  // namespace

std::unique_ptr<UiPageImplBase> PodcastPlayingPage::createPageImpl() const {
    return std::make_unique<PodcastPlayingPageImpl>(feedIndex, episodeIndex, seeking);
}
