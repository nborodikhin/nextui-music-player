#ifndef __MODULE_PODCAST_H__
#define __MODULE_PODCAST_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <SDL2/SDL.h>
#include <stdbool.h>

#include "display_helper.h"
#include "module_common.h"

// Run the podcast playing screen. Plays `episode_index` of `feed_index` (starting in seeking
// state when `seeking` is true), or resumes the active background podcast when `feed_index` < 0.
ModuleExitReason PodcastModule_runPlaying(DisplayContext* display, int feed_index,
                                          int episode_index, bool seeking);

// Check if podcast module is active (playing)
bool PodcastModule_isActive(void);

// Background tick: detect episode end and save progress while in menu
void PodcastModule_backgroundTick(void);

#ifdef __cplusplus
}
#endif

#endif
