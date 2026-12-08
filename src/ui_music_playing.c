#include <stdio.h>
#include <string.h>

#include "defines.h"
#include "api.h"
#include "ui_music_playing.h"
#include "ui_fonts.h"
#include "ui_layers.h"
#include "ui_utils.h"
#include "ui_theme.h"
#include "ui_album_art.h"
#include "lyric_window.h"

// The marquee of the title
static ScrollTextState title_scroll;

// The play time on the status layer. The cache holds what the layer shows,
// thus a frame paints the time only where the value moved. A cache of -1 says
// that the layer holds no time, whatever the position is.
static int  time_x = 0, time_y = 0;
static bool time_position_set = false;
static int  time_shown_second = -1;
static int  time_shown_duration = -1;

// The lyric window on the surface. What the last render drew, thus a frame
// asks for a render only where the window changes.
static int lyrics_shown_current = -1;
static int lyrics_shown_count = 0;

// The spectrum: its box on the animation layer, and the surface that it draws on.
// `spectrum_shown` says whether the last paint of the layer drew bars.
static SDL_Rect     spectrum_box     = {0};
static SDL_Surface* spectrum_surface = NULL;
static bool         spectrum_shown   = false;

static void free_spectrum_surface(void) {
    if (spectrum_surface) {
        SDL_FreeSurface(spectrum_surface);
        spectrum_surface = NULL;
    }
}

// Records the box of the spectrum, and makes its surface where it has none of that size
static void set_spectrum_box(int x, int y, int w, int h) {
    spectrum_box = (SDL_Rect){
        .x = x,
        .y = y,
        .w = w,
        .h = h,
    };
    if (spectrum_surface && spectrum_surface->w == w && spectrum_surface->h == h) return;
    free_spectrum_surface();
    if (w <= 0 || h <= 0) return;
    spectrum_surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
}

// Paints `spectrum` on the animation layer
static void paint_spectrum(const SpectrumData* spectrum) {
    spectrum_shown = spectrum->visible;
    if (!spectrum->visible || !spectrum_surface) return;
    SDL_FillRect(spectrum_surface, NULL, 0);
    Spectrum_paint(spectrum_surface, spectrum);
    UiLayer_blit(spectrum_surface, spectrum_box.x, spectrum_box.y, UI_LAYER_ANIMATION);
}

// Set where the display lost the layers, thus the next frame paints each one
static bool layers_stale = false;

// The gap between two lyric rows
#define LYRIC_ROW_GAP 2

// Draw one playback mode indicator with its right edge at `right_x`. The label
// takes the primary text role and a rule below it where the mode is on, and the
// secondary text role with no rule where it is off. Gives the width that it drew,
// thus a caller places the next one beside it.
static int draw_mode_indicator(SDL_Surface *screen, const char *label, bool on,
                               int right_x, int y) {
    SDL_Color color = Theme_getColor(on ? THEME_ROLE_PRIMARY : THEME_ROLE_SECONDARY, false);
    SDL_Surface *surf = TTF_RenderUTF8_Blended(Fonts_getTiny(), label, color);
    if (!surf) return 0;

    int x = right_x - surf->w;
    int w = surf->w;
    SDL_Rect surf_at = {
        .x = x,
        .y = y,
    };
    SDL_BlitSurface(surf, NULL, screen, &surf_at);
    // The rule takes the color of its label, thus the two cannot drift
    if (on) {
        SDL_Rect rule = {x, y + surf->h, w, SCALE1(1)};
        SDL_FillRect(screen, &rule, SDL_MapRGB(screen->format, color.r, color.g, color.b));
    }
    SDL_FreeSurface(surf);
    return w;
}

int MusicPlaying_lyricRows(int height, int row_h, int gap) {
    if (row_h <= 0 || height < row_h) return 0;
    return (height + gap) / (row_h + gap);
}

void MusicPlaying_drawLyricRow(SDL_Surface* screen, TTF_Font* font, const char* text,
                               SDL_Color color, int x, int y, int max_w) {
    if (!text || !text[0] || max_w <= 0) return;
    SDL_Surface* surf = TTF_RenderUTF8_Blended(font, text, color);
    if (!surf) return;
    SDL_Rect src = {0, 0, surf->w > max_w ? max_w : surf->w, surf->h};
    SDL_Rect surf_at = {
        .x = x,
        .y = y,
        .w = 0,
        .h = 0,
    };
    SDL_BlitSurface(surf, &src, screen, &surf_at);
    SDL_FreeSurface(surf);
}

// Draws the lyric window in the room between `top` and `bottom`, and records
// what it drew. The current lyric takes the primary text role, and each other
// lyric the secondary one. Plain lyrics all take the secondary role.
static void draw_lyric_window(SDL_Surface* screen, const MusicPlayingData* data,
                              int x, int top, int bottom, int max_w) {
    TTF_Font* font = Fonts_getSmall();
    int row_h = TTF_FontHeight(font);
    int gap = SCALE1(LYRIC_ROW_GAP);
    int rows = MusicPlaying_lyricRows(bottom - top, row_h, gap);

    LyricWindow window = LyricWindow_layout(data->lyric_count, data->lyric_current, rows);

    // Plain lyrics have estimated times only, thus no row is marked as the current one
    for (int row = 0; row < window.count; row++) {
        bool current = data->lyrics_synced && row == window.current_row;
        ThemeRole role = current ? THEME_ROLE_PRIMARY : THEME_ROLE_SECONDARY;
        MusicPlaying_drawLyricRow(screen, font, data->lyric_lines[window.first + row].text,
                                  Theme_getColor(role, false), x, top + row * (row_h + gap), max_w);
    }

    lyrics_shown_current = data->lyric_current;
    lyrics_shown_count = data->lyric_count;
}

void MusicPlaying_render(SDL_Surface* screen, int show_setting, const MusicPlayingData* data) {
    GFX_clear(screen);

    // Render album art as triangular background (if available)
    SDL_Surface *album_art = data->art;
    if (album_art && album_art->w > 0 && album_art->h > 0) {
        render_album_art_background(screen, album_art);
    }

    int hw = screen->w;
    int hh = screen->h;


    // === TOP BAR ===
    int top_y = top_of_the_chip_box(screen, chip_height());

    // Format chip
    const char *fmt_name = get_format_name(data->format);
    SDL_Rect chip = draw_chip(screen, fmt_name, SCALE1(PADDING), top_y);

    // Track counter "01 - 03" (smaller, gray) - after the format badge
    char track_str[32];
    snprintf(track_str, sizeof(track_str), "%02d - %02d", data->item_number, data->item_count);
    SDL_Surface *track_surf = TTF_RenderUTF8_Blended(
        Fonts_getTiny(), track_str, Theme_getColor(THEME_ROLE_SECONDARY, false));
    if (track_surf) {
        int track_x = chip.x + chip.w + SCALE1(8);
        int track_y = top_y + (chip.h - track_surf->h) / 2;
        SDL_Rect track_at = {
            .x = track_x,
            .y = track_y,
        };
        SDL_BlitSurface(track_surf, NULL, screen, &track_at);
        SDL_FreeSurface(track_surf);
    }

    // Hardware status (clock, battery) on right
    if (screen_has_status_group(screen)) GFX_blitHardwareGroup(screen, show_setting);

    // === TRACK INFO SECTION ===
    int info_y = total_header_height(screen, chip_height());
    char truncated[256];

    // Each line of the block takes the same width, thus a line that fits the screen
    // never scrolls and a line that does not fit comes in from the edge.
    int max_w_text = hw - SCALE1(PADDING * 1);

    // Artist name (Medium font, gray)
    const char *artist = data->artist[0] ? data->artist : "Unknown Artist";
    UI_truncateText(Fonts_getArtist(), artist, truncated, max_w_text, 0);
    SDL_Surface *artist_surf = TTF_RenderUTF8_Blended(
        Fonts_getArtist(), truncated, Theme_getColor(THEME_ROLE_SECONDARY, false));
    if (artist_surf) {
        SDL_Rect artist_at = {
            .x = SCALE1(PADDING),
            .y = info_y,
        };
        SDL_BlitSurface(artist_surf, NULL, screen, &artist_at);
        info_y += artist_surf->h + SCALE1(2);
        SDL_FreeSurface(artist_surf);
    } else {
        info_y += SCALE1(18);
    }

    // Song title (Regular font extra large, white) - with GPU scrolling animation (no background)
    const char *title = data->title[0] ? data->title : "Unknown Title";
    int title_y = info_y; // Save for GPU scroll

    // Check if text changed and reset scroll state.
    if (strcmp(title_scroll.text, title) != 0) {
        ScrollText_reset(&title_scroll, title, Fonts_getTitle(), max_w_text,
                         THEME_ROLE_PRIMARY, false, true);
    }
    SDL_Color title_color = Theme_getColor(THEME_ROLE_PRIMARY, false);

    // Activate scroll after delay (this render path bypasses ScrollText_render)
    ScrollText_activateAfterDelay(&title_scroll);

    // A title that moves goes on the animation layer, thus the surface holds no
    // title under it. A title at rest goes on the surface, cut at the width of
    // the block.
    if (title_scroll.needs_scroll) {
        title_scroll.last_x = SCALE1(PADDING);
        title_scroll.last_y = title_y;
        title_scroll.last_font = Fonts_getTitle();
        title_scroll.last_color = title_color;
    } else {
        SDL_Surface *title_surf = TTF_RenderUTF8_Blended(
            Fonts_getTitle(), title, title_color);
        if (title_surf) {
            SDL_Rect src = {0, 0, title_surf->w > max_w_text ? max_w_text : title_surf->w,
                            title_surf->h};
            SDL_Rect title_at = {
                .x = SCALE1(PADDING),
                .y = title_y,
                .w = 0,
                .h = 0,
            };
            SDL_BlitSurface(title_surf, &src, screen, &title_at);
            SDL_FreeSurface(title_surf);
        }
    }
    info_y += TTF_FontHeight(Fonts_getTitle()) + SCALE1(2);

    // === SPECTRUM SECTION (GPU rendered) ===
    // The row of the play time and the indicators is the foot of this screen, thus the
    // spectrum stops above it.
    int indicator_h = TTF_FontHeight(Fonts_getTiny()) + SCALE1(1);
    int spec_h = SCALE1(50);
    int spec_y = hh - chip_footer_height(indicator_h) - spec_h;
    int spec_x = SCALE1(PADDING);
    int spec_w = hw - SCALE1(PADDING * 2);

    // Set position for GPU rendering (actual rendering happens in main loop)
    set_spectrum_box(spec_x, spec_y, spec_w, spec_h);

    // The lyric window takes the room between the title and the spectrum. The
    // album name takes its first row where the lyrics are off.
    if (data->lyrics_on) {
        draw_lyric_window(screen, data, SCALE1(PADDING), info_y, spec_y - SCALE1(PADDING), max_w_text);
    } else {
        lyrics_shown_current = -1;
        lyrics_shown_count = 0;
        const char *album = data->album;
        if (album[0]) {
            UI_truncateText(Fonts_getSmall(), album, truncated, max_w_text, 0);
            SDL_Surface *album_surf = TTF_RenderUTF8_Blended(
                Fonts_getSmall(), truncated, Theme_getColor(THEME_ROLE_SECONDARY, false));
            if (album_surf) {
                SDL_Rect album_at = {
                    .x = SCALE1(PADDING),
                    .y = info_y,
                };
                SDL_BlitSurface(album_surf, NULL, screen, &album_at);
                SDL_FreeSurface(album_surf);
            }
        }
    }

    // === BOTTOM BAR ===
    // The screen draws no button hint, thus the row of the play time and the
    // indicators takes the bottom margin of the screen.
    int bottom_y = top_of_the_footer_chip_box(screen, indicator_h);

    // The time is on the status layer, thus the render records its place only
    time_x = SCALE1(PADDING);
    time_y = top_of_the_footer_chip_box(screen, TTF_FontHeight(Fonts_getSmall()));
    time_position_set = true;

    // The indicators fill from the right margin toward the middle.
    int label_x = hw - SCALE1(PADDING);
    label_x -= draw_mode_indicator(screen, "REPEAT", data->repeat, label_x, bottom_y);
    label_x -= SCALE1(12);
    label_x -= draw_mode_indicator(screen, "SHUFFLE", data->shuffle, label_x, bottom_y);
    label_x -= SCALE1(12);
    draw_mode_indicator(screen, "LYRICS", data->lyrics_on, label_x, bottom_y);
}

// True while the marquee of the title has something to draw on the layer
static bool title_marquee_showing(void) {
    return title_scroll.text[0] && title_scroll.needs_scroll && title_scroll.last_font != NULL;
}

// Paints the marquee of the title. A screen that paints with no frame, as a
// seek does, stops the title of a sound that does not play here.
static void paint_title_marquee(bool playing) {
    ScrollText_setPaused(&title_scroll, !playing);
    ScrollText_paintGPU(&title_scroll, title_scroll.last_font, title_scroll.last_color,
                        title_scroll.last_x, title_scroll.last_y);
}

// The animation layer: the spectrum, and the marquee of the title over it.
static void paint_animation_layer(const MusicPlayingData* data) {
    UiLayer_clear(UI_LAYER_ANIMATION);
    paint_spectrum(&data->spectrum);
    if (title_marquee_showing()) paint_title_marquee(data->playing);
}

// The status layer: the play time
static void paint_status_layer(const MusicPlayingData* data) {
    UiLayer_clear(UI_LAYER_STATUS);
    if (!time_position_set) return;

    int position = data->position_ms;
    int duration = data->duration_ms;
    time_shown_second = position / 1000;
    time_shown_duration = duration;

    // The position and the total take one font, thus the two sit on one baseline
    // and the pair is one box. The separator gives a relation and is not a value,
    // thus it goes with the total.
    char pos_str[16];
    format_time(pos_str, position);
    SDL_Surface *pos_surf = TTF_RenderUTF8_Blended(
        Fonts_getSmall(), pos_str, Theme_getColor(THEME_ROLE_PRIMARY, false));
    if (!pos_surf) return;

    char total_str[24];
    char dur_str[16];
    format_time(dur_str, duration);
    snprintf(total_str, sizeof(total_str), "/%s", dur_str);
    SDL_Surface *dur_surf = TTF_RenderUTF8_Blended(
        Fonts_getSmall(), total_str, Theme_getColor(THEME_ROLE_SECONDARY, false));

    int total_w = pos_surf->w + (dur_surf ? dur_surf->w : 0);
    int total_h = pos_surf->h;

    SDL_Surface *combined = SDL_CreateRGBSurfaceWithFormat(0, total_w, total_h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (combined) {
        SDL_FillRect(combined, NULL, 0); // Transparent background
        SDL_Rect pos_at = {
            .x = 0,
            .y = 0,
            .w = 0,
            .h = 0,
        };
        SDL_BlitSurface(pos_surf, NULL, combined, &pos_at);
        if (dur_surf) {
            SDL_Rect dur_at = {
                .x = pos_surf->w,
                .y = 0,
                .w = 0,
                .h = 0,
            };
            SDL_BlitSurface(dur_surf, NULL, combined, &dur_at);
        }
        UiLayer_blit(combined, time_x, time_y, UI_LAYER_STATUS);
        SDL_FreeSurface(combined);
    }

    SDL_FreeSurface(pos_surf);
    if (dur_surf) SDL_FreeSurface(dur_surf);
}

void MusicPlaying_paintLayers(const MusicPlayingData* data) {
    // The screen keeps the selection layer clear
    UiLayer_clear(UI_LAYER_SELECTION);
    paint_status_layer(data);
    paint_animation_layer(data);
}

bool MusicPlaying_frame(const MusicPlayingData* data, bool surface_renders) {
    bool needs_surface = false;
    bool playing = data->playing;

    // The marquee of the title starts after its delay. The title at rest leaves
    // the surface on that frame, thus the surface renders.
    if (ScrollText_needsRender(&title_scroll)) {
        ScrollText_activateAfterDelay(&title_scroll);
        if (title_scroll.needs_scroll) needs_surface = true;
    }

    // The title of a sound that does not play stands still, also on a frame that
    // paints nothing
    ScrollText_setPaused(&title_scroll, !playing);

    // The window follows the current lyric, and it fills when the lyrics arrive
    if (data->lyrics_on) {
        if (data->lyric_current != lyrics_shown_current ||
            data->lyric_count != lyrics_shown_count) {
            needs_surface = true;
        }
    }

    // The bars move on each frame while they draw, and the frame after the
    // last one takes them away. A spectrum that draws nothing needs neither.
    bool repaint_animation = data->spectrum.visible || spectrum_shown;
    if (playing && ScrollText_isScrolling(&title_scroll)) repaint_animation = true;

    // The time moves once a second while the sound plays. A layer that holds no
    // time, after a clear, takes it whatever the position is.
    bool repaint_status = time_position_set &&
                          (time_shown_second < 0 ||
                           (playing && (data->position_ms / 1000 != time_shown_second ||
                                        data->duration_ms != time_shown_duration)));

    if (layers_stale) {
        repaint_status = repaint_animation = true;
        layers_stale = false;
    }

    if (surface_renders) return needs_surface;
    if (repaint_status)    paint_status_layer(data);
    if (repaint_animation) paint_animation_layer(data);
    return needs_surface;
}

void MusicPlaying_invalidate(void) {
    layers_stale = true;
}

void MusicPlaying_leave(void) {
    free_spectrum_surface();
    // The title keeps its place while the screen is away
    ScrollText_setPaused(&title_scroll, true);
    UiLayer_clear(UI_LAYER_STATUS);
    UiLayer_clear(UI_LAYER_ANIMATION);
    spectrum_shown = false;
    time_position_set = false;
    time_shown_second = -1;
    time_shown_duration = -1;
    lyrics_shown_current = -1;
    lyrics_shown_count = 0;
}
