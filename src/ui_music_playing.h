#ifndef __UI_MUSIC_PLAYING_H__
#define __UI_MUSIC_PLAYING_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <stdbool.h>
#include "lyrics.h"
#include "player.h"
#include "spectrum.h"

// The music playing screen: its renderer and the GPU layers that it paints.
// The status layer holds the play time. The animation layer holds the spectrum
// and the marquee of the title. The regular surface holds the rest: the album
// art, the metadata, the lyric window and the playback mode indicators.

// What the music playing screen shows. A pointer stays valid until the module
// collects the data again.
typedef struct {
    AudioFormat        format;
    // The 1-based position of the track in the queue. 0 where it is in no queue.
    int                item_number;
    int                item_count;
    // NULL where the track has no art
    SDL_Surface*       art;
    // "" where unknown
    const char*        artist;
    const char*        title;
    const char*        album;
    bool               shuffle;
    bool               repeat;
    // The setting of the lyrics. Where it is false, `lyric_count` is 0.
    bool               lyrics_on;
    bool               lyrics_synced;
    const LyricLine*   lyric_lines;
    int                lyric_count;
    // -1 where no line is current
    int                lyric_current;
    bool               playing;
    // The target of a scan while LEFT or RIGHT scans
    int                position_ms;
    int                duration_ms;
    SpectrumData       spectrum;
} MusicPlayingData;

// Renders `data` on the surface, and records where each layer element goes.
void MusicPlaying_render(SDL_Surface* screen, int show_setting, const MusicPlayingData* data);

// Paints each layer of the screen from `data`. Call after each render of the
// surface with the same `data`, thus the frame that presents the surface holds
// every element.
void MusicPlaying_paintLayers(const MusicPlayingData* data);

// One frame of the layers. Advances the marquee, and paints each layer that
// `data` changed since its last paint where `surface_renders` is false: a frame
// that renders the surface paints every layer after that render instead.
// Returns true where the surface needs a render: the current lyric or the count
// of lyrics changed, or the marquee of the title starts.
bool MusicPlaying_frame(const MusicPlayingData* data, bool surface_renders);

// Records that the display lost the layers, thus the next frame paints each
// one again whatever its cache holds. Call it from the display-recreated
// callback.
void MusicPlaying_invalidate(void);

// Clears the layers of the screen and forgets where their elements go. Call on
// the way out of the screen, and before the screen goes dark.
void MusicPlaying_leave(void);

// Draws `text` on one row of the lyric window at `x`, `y`. A text wider than
// `max_w` is cut at that width and takes no second row.
void MusicPlaying_drawLyricRow(SDL_Surface* screen, TTF_Font* font, const char* text,
                               SDL_Color color, int x, int y, int max_w);

// Returns the count of lyric rows that fit in `height` pixels with rows `row_h`
// high and `gap` pixels between two rows.
int MusicPlaying_lyricRows(int height, int row_h, int gap);

#ifdef __cplusplus
}
#endif

#endif
