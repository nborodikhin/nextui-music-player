#include "keyboard.h"
#include "keyboard_map.h"
#include "utf8.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// Share of a key's height the glyphs take.
#define KEY_FONT_RATIO 55

// Special keys are set in small caps at this share of the key font.
#define LABEL_FONT_RATIO 78

// Lock LED size as a percentage of the key height, and its inset from the corner.
#define LOCK_LED_HEIGHT_RATIO 15
#define LOCK_LED_INSET_RATIO 15

// The two states of the caps lock LED, packed as 0xRRGGBBAA.
#define LOCK_LED_ON_R  0x00
#define LOCK_LED_ON_G  0xDC
#define LOCK_LED_ON_B  0x00
#define LOCK_LED_OFF_R 0x00
#define LOCK_LED_OFF_G 0x00
#define LOCK_LED_OFF_B 0x00

// A pressed key shrinks to this percentage of its unpressed size.
#define KEY_PRESSED_RATIO 90

// Layout ratios relative to one key unit (or key height for corner radius),
// matching the 4:3 / tg5040 Brick (1024x768, key_unit_size = 73) scaled metrics.
#define INPUT_ROW_GAP_RATIO 33
#define KEY_PADDING_RATIO 9
#define INPUT_TEXT_PADDING_RATIO 50
#define CORNER_RADIUS_RATIO 25

// The alternates panel margin is counted in key paddings.
#define VARIANT_PANEL_MARGIN 2

#define KBD_MIN(a, b) ((a) < (b) ? (a) : (b))
#define KBD_MAX(a, b) ((a) > (b) ? (a) : (b))

struct KeyboardInternal {
    size_t text_limit;
    const Keyboard* keyboard;
    const KeyboardGeometry* geometry;
    int layout_index;
    const KeyboardLayout* current_layout;
    int row;
    int col;
    const Key* current_key;
    ShiftState shift;
    bool pressed;
    bool holding;
    bool hold_consumed;
    bool cancelled;
    bool picking_variant;
    int current_variant;
    const char* current_char;

    TTF_Font* key_font;
    TTF_Font* label_font;
    int font_unit;
};

typedef struct {
    int left;
    int top;
    int width;
    int height;
    int key_unit_size;
    int key_padding;
    int input_text_padding;
    int grid_y_offset;
    TTF_Font* font;
    TTF_Font* label_font;
} KeyboardMetrics;

static void close_fonts(KeyboardInternal* internal) {
    if (internal->label_font && internal->label_font != internal->key_font) {
        TTF_CloseFont(internal->label_font);
    }
    if (internal->key_font) {
        TTF_CloseFont(internal->key_font);
    }
    internal->key_font   = NULL;
    internal->label_font = NULL;
    internal->font_unit  = 0;
}

static TTF_Font* open_font_with(const KeyboardState* state, int pixels) {
    if (pixels < 1) pixels = 1;
    if (state->open_font) {
        return state->open_font(pixels, state->open_font_user_data);
    }
    if (state->font_path) {
        return TTF_OpenFont(state->font_path, pixels);
    }
    return NULL;
}

static void open_fonts(KeyboardState* state, int unit) {
    KeyboardInternal* internal = state->internal;
    if (unit < 1) unit = 1;
    if (unit == internal->font_unit) return;

    close_fonts(internal);
    internal->key_font   = open_font_with(state, unit * KEY_FONT_RATIO / 100);
    internal->label_font = open_font_with(state, unit * KEY_FONT_RATIO * LABEL_FONT_RATIO / 10000);
    if (!internal->label_font) internal->label_font = internal->key_font;
    internal->font_unit = unit;
}

static int row_length(const KeyboardInternal* internal, int row) {
    const KeyboardGeometry* g = internal->geometry;
    if (row < 0 || row >= g->rows) return 0;

    int length = 0;
    while (g->keys[row][length]) length++;
    return length;
}

static void update_current_key(KeyboardInternal* internal) {
    internal->current_key = internal->geometry->keys[internal->row][internal->col];

    const Key* key = internal->current_key;
    if (key->action == KEY_SPACE) {
        internal->current_char = " ";
        return;
    }
    if (key->action != KEY_TEXT) {
        internal->current_char = "";
        return;
    }

    int variant = internal->picking_variant ? internal->current_variant : 0;
    internal->current_char = KeyboardMap_char(internal->current_layout, key,
                                              internal->shift != SHIFT_OFF, variant);
}

static void next_layout(KeyboardInternal* internal) {
    internal->layout_index   = (internal->layout_index + 1) % internal->keyboard->layout_count;
    internal->current_layout = internal->keyboard->layouts[internal->layout_index];
    update_current_key(internal);
}

static void set_shift(KeyboardInternal* internal, ShiftState shift) {
    internal->shift = shift;
    update_current_key(internal);
}

static void tap_shift(KeyboardInternal* internal) {
    set_shift(internal, (internal->shift == SHIFT_OFF) ? SHIFT_ONCE : SHIFT_OFF);
}

static void tap_caps(KeyboardInternal* internal) {
    set_shift(internal, (internal->shift == SHIFT_LOCKED) ? SHIFT_OFF : SHIFT_LOCKED);
}

static void open_variants_panel(KeyboardInternal* internal) {
    internal->picking_variant = true;
    internal->current_variant = 0;
    update_current_key(internal);
}

static void close_variants_panel(KeyboardInternal* internal) {
    internal->picking_variant = false;
    update_current_key(internal);
}

static void set_current_variant(KeyboardInternal* internal, int variant) {
    internal->current_variant = variant;
    update_current_key(internal);
}

static bool move_vertical(KeyboardInternal* internal, int step) {
    int target_row = internal->row + step;
    if (target_row < 0 || target_row >= internal->geometry->rows) {
        return false;
    }

    int target_col = (step > 0) ? internal->current_key->col_down : internal->current_key->col_up;
    if (target_col == KEY_NO_COLUMN) return false;

    int length = row_length(internal, target_row);
    if (target_col >= length) return false;

    const Key* const* keys = internal->geometry->keys[target_row];
    while (target_col < length - 1 && keys[target_col]->action == KEY_SPACER) target_col++;
    while (target_col > 0 && keys[target_col]->action == KEY_SPACER) target_col--;

    if (target_row == internal->row && target_col == internal->col) return false;

    internal->row = target_row;
    internal->col = target_col;
    update_current_key(internal);
    return true;
}

static bool move_horizontal(KeyboardInternal* internal, int step) {
    const Key* const* keys = internal->geometry->keys[internal->row];
    int length             = row_length(internal, internal->row);
    if (length <= 0) return false;

    int old_col = internal->col;
    for (int attempt = 0; attempt < length; attempt++) {
        internal->col = (internal->col + step + length) % length;
        if (keys[internal->col]->action != KEY_SPACER) break;
    }

    if (internal->col == old_col) return false;
    update_current_key(internal);
    return true;
}

static bool append_text(KeyboardState* state, const char* addition) {
    if (!addition) return false;
    size_t length          = strlen(state->text);
    size_t addition_length = strlen(addition);
    if (addition_length == 0) return false;
    if (length + addition_length > state->internal->text_limit) return false;

    memcpy(state->text + length, addition, addition_length + 1);
    return true;
}

static bool backspace(KeyboardState* state) {
    size_t bytes = UTF8_lastCharBytes(state->text);
    if (bytes == 0) return false;

    state->text[strlen(state->text) - bytes] = '\0';
    return true;
}

KeyboardState* Keyboard_create(size_t max_bytes, const char* initial) {
    const Keyboard* keyboard = KeyboardMap_get();
    if (!keyboard || keyboard->layout_count <= 0) return NULL;

    KeyboardState* state       = (KeyboardState*)calloc(1, sizeof(KeyboardState));
    KeyboardInternal* internal = (KeyboardInternal*)calloc(1, sizeof(KeyboardInternal));
    if (!state || !internal) {
        free(internal);
        free(state);
        return NULL;
    }

    size_t limit = KEYBOARD_MAX_INPUT - 1;
    if (max_bytes > 0 && max_bytes < limit) limit = max_bytes;

    // White text on gray buttons by default; the caller overrides these with theme colors.
    //noinspection HardcodedColor
    const SDL_Color white = {255, 255, 255, 255};
    //noinspection HardcodedColor
    const SDL_Color gray = {80, 80, 80, 255};
    //noinspection HardcodedColor
    const SDL_Color dark_gray = {60, 60, 60, 255};
    //noinspection HardcodedColor
    const SDL_Color light_gray = {128, 128, 128, 255};

    state->key_bg            = gray;
    state->special_key_bg    = dark_gray;
    state->selected_key_bg   = light_gray;
    state->key_text          = white;
    state->selected_key_text = white;
    state->input_bg          = dark_gray;
    state->input_text        = white;
    state->internal          = internal;

    internal->text_limit     = limit;
    internal->keyboard       = keyboard;
    internal->geometry       = keyboard->geometry;
    internal->layout_index   = 0;
    internal->current_layout = keyboard->layouts[0];
    internal->row            = keyboard->home_row;
    internal->col            = 1;
    internal->shift          = SHIFT_OFF;

    if (initial && initial[0]) {
        size_t copied = 0;
        while (initial[copied] && copied < limit) {
            int bytes = UTF8_charBytes(initial + copied);
            if (bytes <= 0 || copied + (size_t)bytes > limit) break;
            copied += (size_t)bytes;
        }
        memcpy(state->text, initial, copied);
        state->text[copied] = '\0';
    }
    update_current_key(internal);

    return state;
}

void Keyboard_destroy(KeyboardState* state) {
    if (!state) return;
    if (state->internal) {
        close_fonts(state->internal);
        free(state->internal);
    }
    free(state);
}

static KeyboardActionResult action_result(bool handled) {
    return handled ? KEYBOARD_ACTION_HANDLED : KEYBOARD_ACTION_NOT_HANDLED;
}

KeyboardActionResult Keyboard_handleAction(KeyboardState* state, KeyboardAction action) {
    if (!state || !state->internal) return KEYBOARD_ACTION_NOT_HANDLED;
    KeyboardInternal* internal = state->internal;
    if (state->done) return KEYBOARD_ACTION_NOT_HANDLED;

    const Key* key = internal->current_key;

    switch (action) {
        case KEYBOARD_ACTION_MOVE_UP:
            if (internal->picking_variant || internal->holding) return KEYBOARD_ACTION_NOT_HANDLED;
            return action_result(move_vertical(internal, -1));

        case KEYBOARD_ACTION_MOVE_DOWN:
            if (internal->picking_variant || internal->holding) return KEYBOARD_ACTION_NOT_HANDLED;
            return action_result(move_vertical(internal, 1));

        case KEYBOARD_ACTION_MOVE_LEFT:
            if (internal->picking_variant) {
                if (internal->current_variant > 0) {
                    set_current_variant(internal, internal->current_variant - 1);
                    return KEYBOARD_ACTION_HANDLED;
                }
                return KEYBOARD_ACTION_NOT_HANDLED;
            }
            if (internal->holding) return KEYBOARD_ACTION_NOT_HANDLED;
            return action_result(move_horizontal(internal, -1));

        case KEYBOARD_ACTION_MOVE_RIGHT:
            if (internal->picking_variant) {
                int variant_count = KeyboardMap_charCount(internal->current_layout, key);
                if (internal->current_variant < variant_count - 1) {
                    set_current_variant(internal, internal->current_variant + 1);
                    return KEYBOARD_ACTION_HANDLED;
                }
                return KEYBOARD_ACTION_NOT_HANDLED;
            }
            if (internal->holding) return KEYBOARD_ACTION_NOT_HANDLED;
            return action_result(move_horizontal(internal, 1));

        case KEYBOARD_ACTION_CANCEL_HELD_KEY:
            if (internal->holding && !internal->cancelled &&
                key->action != KEY_TEXT && key->action != KEY_SPACE) {
                internal->cancelled     = true;
                internal->hold_consumed = true;
                internal->pressed       = false;
                return KEYBOARD_ACTION_HANDLED;
            }
            return KEYBOARD_ACTION_NOT_HANDLED;

        case KEYBOARD_ACTION_KEY_PRESS:
            internal->holding   = true;
            internal->cancelled = false;
            internal->pressed   = true;
            if (key->action == KEY_BACKSPACE) {
                internal->hold_consumed = true;
                backspace(state);
            } else {
                internal->hold_consumed = false;
            }
            return KEYBOARD_ACTION_HANDLED;

        case KEYBOARD_ACTION_KEY_REPEAT:
            if (internal->holding && !internal->cancelled && key->action == KEY_BACKSPACE) {
                return action_result(backspace(state));
            }
            return KEYBOARD_ACTION_NOT_HANDLED;

        case KEYBOARD_ACTION_KEY_HOLD:
            if (internal->holding && !internal->hold_consumed && !internal->picking_variant &&
                key->action == KEY_TEXT) {
                open_variants_panel(internal);
                return KEYBOARD_ACTION_HANDLED;
            }
            return KEYBOARD_ACTION_NOT_HANDLED;

        case KEYBOARD_ACTION_KEY_RELEASE:
            if (!internal->holding) return KEYBOARD_ACTION_NOT_HANDLED;
            internal->pressed = false;
            if (internal->hold_consumed) {
                internal->holding   = false;
                internal->cancelled = false;
                close_variants_panel(internal);
                return KEYBOARD_ACTION_HANDLED;
            }
            switch (key->action) {
                case KEY_TEXT:
                case KEY_SPACE:
                    append_text(state, internal->current_char);
                    if (internal->shift == SHIFT_ONCE) set_shift(internal, SHIFT_OFF);
                    break;
                case KEY_CAPS:
                    tap_caps(internal);
                    break;
                case KEY_SHIFT:
                    tap_shift(internal);
                    break;
                case KEY_LANG:
                    next_layout(internal);
                    break;
                case KEY_ENTER:
                    state->done = true;
                    break;
                case KEY_CANCEL:
                    state->cancelled = true;
                    state->done      = true;
                    break;
                case KEY_SPACER:
                case KEY_TAB:
                case KEY_BACKSPACE:
                    break;
            }
            internal->holding = false;
            close_variants_panel(internal);
            if (state->done) {
                return state->cancelled ? KEYBOARD_ACTION_CANCEL : KEYBOARD_ACTION_ENTER;
            }
            return KEYBOARD_ACTION_HANDLED;

        case KEYBOARD_ACTION_KEY_CANCEL:
            if (!internal->holding && !internal->pressed && !internal->picking_variant) {
                return KEYBOARD_ACTION_NOT_HANDLED;
            }
            internal->holding       = false;
            internal->hold_consumed = false;
            internal->cancelled     = false;
            internal->pressed       = false;
            close_variants_panel(internal);
            return KEYBOARD_ACTION_HANDLED;

        case KEYBOARD_ACTION_BACK:
            if (state->text[0] == '\0') {
                state->cancelled = true;
                state->done      = true;
                return KEYBOARD_ACTION_CANCEL;
            }
            return action_result(backspace(state));

        case KEYBOARD_ACTION_BACKSPACE:
            return action_result(backspace(state));

        case KEYBOARD_ACTION_SHIFT:
            tap_shift(internal);
            return KEYBOARD_ACTION_HANDLED;

        case KEYBOARD_ACTION_CAPS:
            tap_caps(internal);
            return KEYBOARD_ACTION_HANDLED;

        case KEYBOARD_ACTION_NEXT_LAYOUT:
            next_layout(internal);
            return KEYBOARD_ACTION_HANDLED;

        case KEYBOARD_ACTION_CONFIRM:
            state->done = true;
            return KEYBOARD_ACTION_ENTER;
    }

    return KEYBOARD_ACTION_NOT_HANDLED;
}

static int key_unit_for(const KeyboardGeometry* g, int width, int height) {
    int by_height = height * 100 / ((g->rows + 1) * 100 + INPUT_ROW_GAP_RATIO);
    int by_width  = (int)(width / g->width);
    return KBD_MAX(1, KBD_MIN(by_height, by_width));
}

static KeyboardMetrics compute_metrics(KeyboardState* state, SDL_Surface* surface) {
    const KeyboardGeometry* g = state->internal->geometry;
    KeyboardMetrics m;

    m.key_unit_size      = key_unit_for(g, surface->w, surface->h);
    m.key_padding        = KBD_MAX(1, m.key_unit_size * KEY_PADDING_RATIO / 100);
    m.input_text_padding = KBD_MAX(2, m.key_unit_size * INPUT_TEXT_PADDING_RATIO / 100);

    open_fonts(state, m.key_unit_size);
    m.font       = state->internal->key_font;
    m.label_font = state->internal->label_font;

    int input_row_gap = m.key_unit_size * INPUT_ROW_GAP_RATIO / 100;
    m.grid_y_offset   = m.key_unit_size + input_row_gap;
    m.width           = (int)(g->width * m.key_unit_size);
    m.height          = m.grid_y_offset + g->rows * m.key_unit_size;
    m.left            = (surface->w - m.width) / 2;
    m.top             = (surface->h - m.height) / 2;

    return m;
}

static SDL_Rect key_rect(const KeyboardMetrics* m, SDL_Rect key_cell) {
    SDL_Rect r = {
        key_cell.x + m->key_padding,
        key_cell.y + m->key_padding,
        key_cell.w - 2 * m->key_padding,
        key_cell.h - 2 * m->key_padding,
    };
    return r;
}

static SDL_Rect input_rect(const KeyboardMetrics* m) {
    SDL_Rect cell = {m->left, m->top, m->width, m->key_unit_size};
    return key_rect(m, cell);
}

static uint32_t map_opaque(const SDL_Surface* surface, SDL_Color color) {
    return SDL_MapRGBA(surface->format, color.r, color.g, color.b, 255);
}

static void render_rounded_rect_bg(SDL_Surface* surface, int x, int y, int w, int h, uint32_t color) {
    if (w <= 0 || h <= 0) return;

    int r = h * CORNER_RADIUS_RATIO / 100;
    if (r > h / 4) r = h / 4;
    if (r > w / 4) r = w / 4;

    if (h - 2 * r > 0) {
        SDL_Rect fill_rect = {x, y + r, w, h - 2 * r};
        SDL_FillRect(surface, &fill_rect, color);
    }

    for (int dy = 0; dy < r; dy++) {
        int yd    = r - dy;
        int inset = r - (int)sqrtf((float)(r * r - yd * yd));
        int row_w = w - 2 * inset;
        if (row_w <= 0) continue;

        SDL_Rect top_rect = {x + inset, y + dy, row_w, 1};
        SDL_FillRect(surface, &top_rect, color);

        SDL_Rect bottom_rect = {x + inset, y + h - 1 - dy, row_w, 1};
        SDL_FillRect(surface, &bottom_rect, color);
    }
}

static void fill_circle(SDL_Surface* surface, int cx, int cy, int radius, uint32_t color) {
    for (int dy = -radius; dy <= radius; dy++) {
        int dx             = (int)(sqrt((double)(radius * radius - dy * dy)) + 0.5);
        SDL_Rect fill_rect = {cx - dx, cy + dy, dx * 2, 1};
        SDL_FillRect(surface, &fill_rect, color);
    }
}

static SDL_Rect press(SDL_Rect rect) {
    int w          = rect.w * KEY_PRESSED_RATIO / 100;
    int h          = rect.h * KEY_PRESSED_RATIO / 100;
    SDL_Rect shrunk = {
        rect.x + (rect.w - w) / 2,
        rect.y + (rect.h - h) / 2,
        w,
        h,
    };
    return shrunk;
}

static const char* key_label(const KeyboardLayout* layout, const Key* key, bool shifted) {
    if (key->label) return key->label;
    return KeyboardMap_char(layout, key, shifted, 0);
}

static void draw_label(SDL_Surface* surface, TTF_Font* font, const char* label,
                       SDL_Color color, SDL_Rect rect) {
    if (!font || !label || label[0] == '\0') return;

    SDL_Surface* text_surface = TTF_RenderUTF8_Blended(font, label, color);
    if (!text_surface) return;

    SDL_Rect surface_at = {
        rect.x + (rect.w - text_surface->w) / 2,
        rect.y + (rect.h - text_surface->h) / 2,
        text_surface->w,
        text_surface->h,
    };
    SDL_BlitSurface(text_surface, NULL, surface, &surface_at);
    SDL_FreeSurface(text_surface);
}

static void render_input(SDL_Surface* surface, const KeyboardState* state, const KeyboardMetrics* m,
                         const SDL_Rect* field, const char* text) {
    render_rounded_rect_bg(surface, field->x, field->y, field->w, field->h,
                           map_opaque(surface, state->input_bg));
    if (!text || text[0] == '\0' || !m->font) return;

    int text_w = 0;
    TTF_SizeUTF8(m->font, text, &text_w, NULL);
    int inner_x = field->x + m->input_text_padding;
    int inner_w = field->w - m->input_text_padding * 2;
    if (inner_w <= 0) return;

    SDL_Surface* text_surface = TTF_RenderUTF8_Blended(m->font, text, state->input_text);
    if (!text_surface) return;

    SDL_Rect clip = {0, 0, text_surface->w, text_surface->h};
    if (text_w > inner_w) {
        clip.x = text_w - inner_w;
        clip.w = inner_w;
    }
    SDL_Rect surface_at = {
        inner_x,
        field->y + (field->h - text_surface->h) / 2,
        clip.w,
        text_surface->h,
    };
    SDL_BlitSurface(text_surface, &clip, surface, &surface_at);
    SDL_FreeSurface(text_surface);
}

static void render_variants(SDL_Surface* surface, const KeyboardState* state, const KeyboardMetrics* m,
                            const KeyboardLayout* layout, const Key* key,
                            SDL_Rect anchor, bool shifted, int selected_variant) {
    int count = KeyboardMap_charCount(layout, key);
    if (count <= 0) return;

    int pitch   = m->key_unit_size * KEY_PRESSED_RATIO / 100;
    int margin  = m->key_padding * VARIANT_PANEL_MARGIN;
    int panel_w = pitch * count + margin * 2;
    int panel_h = pitch + margin * 2;

    int panel_x = anchor.x + anchor.w / 2 - panel_w / 2;
    if (panel_x < 0) panel_x = 0;
    if (panel_x + panel_w > surface->w) panel_x = surface->w - panel_w;

    int panel_y = anchor.y - margin - panel_h;
    if (panel_y < m->top) panel_y = anchor.y + anchor.h + margin;

    render_rounded_rect_bg(surface, panel_x, panel_y, panel_w, panel_h,
                           map_opaque(surface, state->input_bg));

    for (int index = 0; index < count; index++) {
        SDL_Rect cell = {
            panel_x + margin + index * pitch,
            panel_y + margin,
            pitch,
            pitch,
        };
        SDL_Rect rect = key_rect(m, cell);

        bool selected   = (index == selected_variant);
        SDL_Color bg    = selected ? state->key_bg : state->input_bg;
        SDL_Color label = selected ? state->key_text : state->input_text;

        render_rounded_rect_bg(surface, rect.x, rect.y, rect.w, rect.h, map_opaque(surface, bg));
        draw_label(surface, m->font, KeyboardMap_char(layout, key, shifted, index), label, rect);
    }
}

void Keyboard_render(KeyboardState* state, SDL_Surface* surface) {
    if (!state || !state->internal || !surface) return;

    SDL_FillRect(surface, NULL, 0);

    const KeyboardInternal* internal = state->internal;
    const KeyboardLayout* layout     = internal->current_layout;
    bool shifted                     = (internal->shift != SHIFT_OFF);
    KeyboardMetrics m                = compute_metrics(state, surface);

    SDL_Rect field = input_rect(&m);
    render_input(surface, state, &m, &field, state->text);

    SDL_Rect cursor_rect  = {0, 0, 0, 0};
    const Key* cursor_key = NULL;

    int next_layout_index  = (internal->layout_index + 1) % internal->keyboard->layout_count;
    const char* lang_label = internal->keyboard->layouts[next_layout_index]->name;

    uint32_t regular_bg  = map_opaque(surface, state->key_bg);
    uint32_t special_bg  = map_opaque(surface, state->special_key_bg);
    uint32_t selected_bg = map_opaque(surface, state->selected_key_bg);

    for (int row = 0; layout->geometry->keys[row]; row++) {
        const Key* const* keys = layout->geometry->keys[row];

        for (int col = 0; keys[col]; col++) {
            const Key* key = keys[col];
            if (key->action == KEY_SPACER) continue;

            const char* label = (key->action != KEY_LANG)
                                    ? key_label(layout, key, shifted)
                                    : lang_label;

            int left_px  = (int)(key->left * m.key_unit_size);
            int right_px = (int)((key->left + key->width) * m.key_unit_size);

            SDL_Rect key_cell = {
                m.left + left_px,
                m.top + m.grid_y_offset + row * m.key_unit_size,
                right_px - left_px,
                m.key_unit_size,
            };

            SDL_Rect rect = key_rect(&m, key_cell);
            bool selected = (row == internal->row && col == internal->col);
            if (selected && internal->pressed) rect = press(rect);

            uint32_t bg = regular_bg;
            if (selected) {
                bg = selected_bg;
            } else if (key->action != KEY_TEXT) {
                bg = special_bg;
            }
            render_rounded_rect_bg(surface, rect.x, rect.y, rect.w, rect.h, bg);

            if (key->action == KEY_CAPS) {
                int radius    = KBD_MAX(1, rect.h * LOCK_LED_HEIGHT_RATIO / 100);
                int led_inset = radius + KBD_MAX(1, rect.h * LOCK_LED_INSET_RATIO / 100);
                uint32_t led  = (internal->shift == SHIFT_LOCKED)
                                    ? SDL_MapRGBA(surface->format, LOCK_LED_ON_R, LOCK_LED_ON_G, LOCK_LED_ON_B, 255)
                                    : SDL_MapRGBA(surface->format, LOCK_LED_OFF_R, LOCK_LED_OFF_G, LOCK_LED_OFF_B, 255);
                fill_circle(surface, rect.x + rect.w - led_inset, rect.y + led_inset, radius, led);
            }

            TTF_Font* font        = key->action != KEY_TEXT ? m.label_font : m.font;
            SDL_Color label_color = selected ? state->selected_key_text : state->key_text;
            draw_label(surface, font, label, label_color, rect);

            if (selected) {
                cursor_rect = rect;
                cursor_key  = key;
            }
        }
    }

    if (internal->picking_variant && cursor_key) {
        render_variants(surface, state, &m, layout, cursor_key, cursor_rect, shifted,
                        internal->current_variant);
    }
}
