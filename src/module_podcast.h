#ifndef __MODULE_PODCAST_H__
#define __MODULE_PODCAST_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <SDL2/SDL.h>
#include <stdbool.h>

#include "display_helper.h"
#include "module_common.h"

// Runs the playing screen of the episode that the podcast session plays. Returns at once when
// the session has no episode.
ModuleExitReason PodcastModule_runPlaying(DisplayContext* display);

#ifdef __cplusplus
}
#endif

#endif
