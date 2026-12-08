#ifndef __UI_RADIO_PLAYING_H__
#define __UI_RADIO_PLAYING_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <SDL2/SDL.h>
#include <stdbool.h>
#include "radio.h"
#include "spectrum.h"

// The radio playing screen: its renderer and the GPU layers that it paints.
// The status layer holds the row of the state: the bitrate and the word of the
// state. The animation layer holds the spectrum and the fill of the buffer.
// The regular surface holds the rest: the artwork, the metadata and the track
// of the buffer.

// What the radio playing screen shows. A pointer stays valid until the module
// collects the data again.
typedef struct {
    RadioState         state;
    // True while a station waits for its screen, before its stream starts. The
    // screen then says that it connects, whatever `state` says.
    bool               waiting_to_start;
    // The 1-based position of the station in the station list. 0 where it is not in the list.
    int                item_number;
    int                item_count;
    // NULL where the station has no art, or while the art loads
    SDL_Surface*       art;
    // From the station list. "" where the station is not in the list.
    const char*        station_name;
    const char*        genre;
    const char*        slogan;
    // From the metadata of the stream. "" where the stream gives none.
    const char*        stream_name;
    const char*        artist;
    const char*        title;
    int                bitrate_kbps;
    // 0..1
    float              buffer_level;
    // The message of the error. "" where the state is not RADIO_STATE_ERROR.
    const char*        error;
    SpectrumData       spectrum;
} RadioPlayingData;

// Renders `data` on the surface, and records where each layer element goes.
void RadioPlaying_render(SDL_Surface* screen, int show_setting, const RadioPlayingData* data);

// Paints each layer of the screen from `data`. Call after each render of the
// surface with the same `data`, thus the frame that presents the surface holds
// every element.
void RadioPlaying_paintLayers(const RadioPlayingData* data);

// One frame of the layers. Paints each layer that `data` changed since its last
// paint where `surface_renders` is false: a frame that renders the surface paints
// every layer after that render instead. Returns true where the surface needs a
// render: the track of the buffer comes or goes with the state.
bool RadioPlaying_frame(const RadioPlayingData* data, bool surface_renders);

// Records that the display lost the layers, thus the next frame paints each
// one again whatever its cache holds. Call it from the display-recreated
// callback.
void RadioPlaying_invalidate(void);

// Clears the layers of the screen and forgets where their elements go. Call on
// the way out of the screen, and before the screen goes dark.
void RadioPlaying_leave(void);

#ifdef __cplusplus
}
#endif

#endif
