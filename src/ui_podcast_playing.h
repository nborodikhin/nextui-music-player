#ifndef __UI_PODCAST_PLAYING_H__
#define __UI_PODCAST_PLAYING_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <SDL2/SDL.h>
#include <stdbool.h>
#include "spectrum.h"

// The podcast playing screen: its renderer and the GPU layers that it paints.
// The status layer holds the row of the play time and the fill of the progress
// bar. The animation layer holds the spectrum and the marquee of the episode
// title. The regular surface holds the rest: the artwork, the metadata, the
// description and the track of the progress bar.

// What the podcast playing screen shows. A pointer stays valid until the module
// collects the data again.
typedef struct {
    // False where the feed or the episode is not found. Then the text fields are not valid
    bool               episode_valid;
    // The 1-based position of the episode among the downloaded episodes of the feed, or
    // among all episodes where it is not downloaded
    int                item_number;
    int                item_count;
    // NULL where the feed has no artwork
    SDL_Surface*       art;
    const char*        feed_title;
    const char*        title;
    const char*        description;
    float              playback_speed;
    bool               playing;
    // The target of a scan while LEFT or RIGHT scans
    int                position_ms;
    int                duration_ms;
    SpectrumData       spectrum;
} PodcastPlayingData;

// Renders `data` on the surface, and records where each layer element goes.
void PodcastPlaying_render(SDL_Surface* screen, int show_setting, const PodcastPlayingData* data);

// Paints each layer of the screen from `data`. Call after each render of the
// surface with the same `data`, thus the frame that presents the surface holds
// every element.
void PodcastPlaying_paintLayers(const PodcastPlayingData* data);

// One frame of the layers. Advances the marquee, and paints each layer that
// `data` changed since its last paint where `surface_renders` is false: a frame
// that renders the surface paints every layer after that render instead.
// Returns true where the surface needs a render: the marquee of the title starts.
bool PodcastPlaying_frame(const PodcastPlayingData* data, bool surface_renders);

// Records that the display lost the layers, thus the next frame paints each
// one again whatever its cache holds. Call it from the display-recreated
// callback.
void PodcastPlaying_invalidate(void);

// Clears the layers of the screen and forgets where their elements go. Call on
// the way out of the screen, and before the screen goes dark.
void PodcastPlaying_leave(void);

#ifdef __cplusplus
}
#endif

#endif
