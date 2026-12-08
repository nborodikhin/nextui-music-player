#ifndef __SPECTRUM_H__
#define __SPECTRUM_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include <SDL2/SDL.h>
#include "player.h"

#define SPECTRUM_BARS PLAYER_SPECTRUM_LEVELS

typedef enum {
    SPECTRUM_STYLE_VERTICAL = 0, // Vertical gradient within each bar (default)
    SPECTRUM_STYLE_SOLID,        // One bar color, from the theme
    SPECTRUM_STYLE_RAINBOW,      // Rainbow gradient across bars
    SPECTRUM_STYLE_MAGNITUDE,    // Green (low) to red (high) like VU meter
    SPECTRUM_STYLE_COUNT
} SpectrumStyle;

// What the spectrum shows. A level is 0..1.
typedef struct {
    float         bars[SPECTRUM_BARS];
    float         peaks[SPECTRUM_BARS];
    // A lid on each bar and each peak
    float         ceiling;
    SpectrumStyle style;
    // False where the spectrum shows nothing
    bool          visible;
} SpectrumData;

void Spectrum_init(void);
void Spectrum_quit(void);

// Take the bars and the ceiling to nothing. A source that starts - a station that
// the user selects - calls this, thus the sound that went does not fall on the
// screen of the sound that comes.
void Spectrum_reset(void);

// Advances the bars, the peaks and the ceiling to the current time, and fills `data`.
void Spectrum_collect(SpectrumData* data);

// Draws `data` on `surface`, over all of its area. Draws nothing where `data->visible`
// is false. Does not clear `surface`.
void Spectrum_paint(SDL_Surface* surface, const SpectrumData* data);

// Rotate through each style and then off. The only control of the spectrum.
void Spectrum_cycleNext(void);

// --- Internal: spectrum_ceiling.c ---

// The ceiling logic of the spectrum.
//
// It is used to implement opening animation, where spectrogram gradually rises
// (on the bar level) over a short period of time.
//
// The ceiling has no fall of its own - on sound stop spectrum bars fall
// at their natural fall rate, and the owner clears the ceiling after that.

typedef struct {
    float    value;
    uint32_t last_ms;
    bool     started;
} SpectrumCeiling;

// Reset the ceiling animation.
void SpectrumCeiling_clear(SpectrumCeiling* ceiling);

// Advance the ceiling animation to the time `now_ms`.
//
// Pass true in `sound_is_playing` to count the period since the last tick as part
// of the rise. Pass false to keep the value and take that period with it, as
// buffering time must not raise the ceiling.
void SpectrumCeiling_tick(SpectrumCeiling* ceiling, bool sound_is_playing, uint32_t now_ms);

// Current value of the ceiling, 0..1. At 0, spectrogram should not be drawn.
float SpectrumCeiling_value(const SpectrumCeiling* ceiling);

#ifdef __cplusplus
}
#endif

#endif
