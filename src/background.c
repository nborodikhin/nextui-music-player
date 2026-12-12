#include "background.h"
#include "radio.h"
#include "music_session.h"
#include "podcast_session.h"
#include "module_common.h"

static BackgroundPlayerType active_bg = BG_NONE;

void Background_setActive(BackgroundPlayerType type) {
    active_bg = type;
}

BackgroundPlayerType Background_getActive(void) {
    return active_bg;
}

void Background_stopAll(void) {
    switch (active_bg) {
        case BG_MUSIC:
            MusicSession_stop();
            break;
        case BG_RADIO:
            Radio_stop();
            break;
        case BG_PODCAST:
            PodcastSession_stop();
            break;
        case BG_NONE:
            break;
    }
    if (active_bg != BG_NONE) {
        ModuleCommon_setAutosleepDisabled(false);
    }
    active_bg = BG_NONE;
}

bool Background_isPlaying(void) {
    switch (active_bg) {
        case BG_MUSIC:
            return MusicSession_isActive();
        case BG_RADIO:
            return Radio_isActive();
        case BG_PODCAST:
            return PodcastSession_isActive();
        case BG_NONE:
            break;
    }
    return false;
}

void Background_frameTick(bool quit_requested) {
    if (!quit_requested) Background_tick();
}

void Background_tick(void) {
    switch (active_bg) {
        case BG_MUSIC:
            MusicSession_tick();
            break;
        case BG_RADIO:
            // Radio streams are self-sustaining, just check if still active
            if (!Radio_isActive()) {
                ModuleCommon_setAutosleepDisabled(false);
                active_bg = BG_NONE;
            }
            break;
        case BG_PODCAST:
            PodcastSession_tick();
            break;
        case BG_NONE:
            break;
    }
}
