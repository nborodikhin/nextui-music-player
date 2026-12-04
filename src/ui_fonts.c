#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#include "defines.h"
#include "api.h"
#include "config.h"
#include "ui_fonts.h"
#include "utf8.h"

// A glyph takes about this much of the ascent, where the font gives no usable
// metrics for it.
#define X_HEIGHT_OF_ASCENT 0.52f
#define CAP_HEIGHT_OF_ASCENT 0.70f
#define DIGIT_HEIGHT_OF_ASCENT 0.72f

int Fonts_getMetric(TTF_Font* font, FontMetric metric) {
    if (!font) return 0;

    char sample;
    float fallback;

    switch (metric) {
        case FONT_METRIC_ASCENT:    return TTF_FontAscent(font);
        case FONT_METRIC_DESCENT:   return TTF_FontDescent(font);
        case FONT_METRIC_HEIGHT:    return TTF_FontHeight(font);
        case FONT_METRIC_LINE_SKIP: return TTF_FontLineSkip(font);
        case FONT_METRIC_LINE_HEIGHT: {
            int line_skip = TTF_FontLineSkip(font);
            int height = TTF_FontHeight(font);
            return line_skip > height ? line_skip : height;
        }

        case FONT_METRIC_X_HEIGHT:     sample = 'x'; fallback = X_HEIGHT_OF_ASCENT;     break;
        case FONT_METRIC_CAP_HEIGHT:   sample = 'H'; fallback = CAP_HEIGHT_OF_ASCENT;   break;
        case FONT_METRIC_DIGIT_HEIGHT: sample = '0'; fallback = DIGIT_HEIGHT_OF_ASCENT; break;

        default: return 0;
    }

    int ascent = TTF_FontAscent(font);
    if (ascent <= 0) return 0;

    int minx, maxx, miny, maxy, advance;
    if (TTF_GlyphMetrics(font, sample, &minx, &maxx, &miny, &maxy, &advance) == 0) {
        // maxy is the top of the glyph above the baseline. A face where the
        // glyph reaches the ascender line gives the whole ascent, which is not
        // the height of that glyph. Some fonts of the platform report exactly
        // that. Take the metrics only where they give a height that a face can
        // have.
        if (maxy > 0 && maxy <= ascent - ascent / 5) return maxy;
    }

    return (int)(ascent * fallback);
}

// The font of NextUI. CFG_getFontFile() gives the name of the file that the
// user selected, and each font of the system is in RES_PATH.
static char font_path[MAX_PATH];

// Font sizes
#define FONT_TITLE_SIZE 28
#define FONT_XLARGE_SIZE 36

// App fonts at various sizes
typedef struct {
    TTF_Font* xlarge;  // 36pt
    TTF_Font* title;   // 28pt
    TTF_Font* large;   // 16pt
    TTF_Font* medium;  // 14pt
    TTF_Font* small;   // 12pt
    TTF_Font* tiny;    // 10pt
} AppFonts;

static AppFonts app_font = {0};

// Resolve the font of the system. CFG_getFontFile() cannot give NULL, because
// it returns an array of the settings struct, and CFG_setFontFile() goes back to
// the default where the file that the user selected is not there.
static void resolve_font_path(void) {
    snprintf(font_path, sizeof(font_path), "%s/%s", RES_PATH, CFG_getFontFile());
}

// Open the font of the system at one size, in the style that the user
// selected. NextUI gives each of its own fonts that style, thus a font that
// misses it draws lighter than every other screen of the device.
static TTF_Font* open_styled(int pixels) {
    TTF_Font* font = TTF_OpenFont(font_path, pixels);
    if (font) TTF_SetFontStyle(font, CFG_getFontStyle());
    return font;
}

void Fonts_load(void) {
    resolve_font_path();
    app_font.xlarge = open_styled(SCALE1(FONT_XLARGE_SIZE));
    app_font.title = open_styled(SCALE1(FONT_TITLE_SIZE));
    app_font.large = open_styled(SCALE1(FONT_LARGE));
    app_font.medium = open_styled(SCALE1(FONT_MEDIUM));
    app_font.small = open_styled(SCALE1(FONT_SMALL));
    app_font.tiny = open_styled(SCALE1(FONT_TINY));
}

bool Fonts_hasGlyph(void* context, const char* c) {
    TTF_Font* font = (TTF_Font*)context;
    if (!font) return true;

    // Every character the maps use is in the BMP, so the 16-bit lookup covers
    // them; the device's SDL_ttf is too old for the 32-bit one
    Uint32 code = UTF8_codepoint(c);
    if (code > 0xFFFF) return false;
    return TTF_GlyphIsProvided(font, (Uint16)code) != 0;
}

void Fonts_unload(void) {
    if (app_font.xlarge) { TTF_CloseFont(app_font.xlarge); app_font.xlarge = NULL; }
    if (app_font.title) { TTF_CloseFont(app_font.title); app_font.title = NULL; }
    if (app_font.large) { TTF_CloseFont(app_font.large); app_font.large = NULL; }
    if (app_font.medium) { TTF_CloseFont(app_font.medium); app_font.medium = NULL; }
    if (app_font.small) { TTF_CloseFont(app_font.small); app_font.small = NULL; }
    if (app_font.tiny) { TTF_CloseFont(app_font.tiny); app_font.tiny = NULL; }
}

// Font accessors
TTF_Font* Fonts_getXLarge(void) { return app_font.xlarge; }
TTF_Font* Fonts_getTitle(void) { return app_font.title; }
TTF_Font* Fonts_getArtist(void) { return app_font.medium; }
TTF_Font* Fonts_getAlbum(void) { return app_font.small; }
TTF_Font* Fonts_getLarge(void) { return app_font.large; }
TTF_Font* Fonts_getMedium(void) { return app_font.medium; }
TTF_Font* Fonts_getSmall(void) { return app_font.small; }
TTF_Font* Fonts_getTiny(void) { return app_font.tiny; }

TTF_Font* Fonts_getStepped(TTF_Font* base, int steps) {
    if (!base) return NULL;
    TTF_Font* scale[4] = {
        app_font.tiny,
        app_font.small,
        app_font.medium,
        app_font.large,
    };
    for (int i = 0; i < 4; i++) {
        if (scale[i] && scale[i] == base) {
            int target = i + steps;
            if (target < 0) target = 0;
            if (target > 3) target = 3;
            return scale[target] ? scale[target] : base;
        }
    }
    return base;
}

TTF_Font* Fonts_open(int pixels) {
    if (pixels < 1) pixels = 1;
    return open_styled(pixels);
}

