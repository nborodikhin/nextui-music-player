#ifndef __KEYBOARD_H__
#define __KEYBOARD_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

// Longest text the keyboard takes, see Keyboard_create.
#define KEYBOARD_MAX_INPUT 512

typedef struct KeyboardInternal KeyboardInternal;

typedef enum {
    KEYBOARD_ACTION_MOVE_UP,
    KEYBOARD_ACTION_MOVE_DOWN,
    KEYBOARD_ACTION_MOVE_LEFT,
    KEYBOARD_ACTION_MOVE_RIGHT,
    KEYBOARD_ACTION_CANCEL_HELD_KEY,
    KEYBOARD_ACTION_KEY_PRESS,
    KEYBOARD_ACTION_KEY_REPEAT,
    KEYBOARD_ACTION_KEY_HOLD,
    KEYBOARD_ACTION_KEY_RELEASE,
    KEYBOARD_ACTION_KEY_CANCEL,
    KEYBOARD_ACTION_BACK,
    KEYBOARD_ACTION_BACKSPACE,
    KEYBOARD_ACTION_SHIFT,
    KEYBOARD_ACTION_CAPS,
    KEYBOARD_ACTION_NEXT_LAYOUT,
    KEYBOARD_ACTION_CONFIRM,
} KeyboardAction;

typedef enum {
    KEYBOARD_ACTION_NOT_HANDLED,
    KEYBOARD_ACTION_HANDLED,
    KEYBOARD_ACTION_ENTER,
    KEYBOARD_ACTION_CANCEL,
} KeyboardActionResult;

typedef struct {
    SDL_Color key_bg;
    SDL_Color special_key_bg;
    SDL_Color selected_key_bg;
    SDL_Color key_text;
    SDL_Color selected_key_text;
    SDL_Color input_bg;
    SDL_Color input_text;

    // Optional font opener for a target pixel height.
    // When NULL, keyboard.c falls back to `font_path` with TTF_OpenFont().
    TTF_Font* (*open_font)(int pixels, void* user_data);
    void* open_font_user_data;
    const char* font_path;

    char text[KEYBOARD_MAX_INPUT];
    bool done;
    bool cancelled;

    // Internal session state managed by keyboard.c.
    KeyboardInternal* internal;
} KeyboardState;

// Create a keyboard session with optional `initial` text, capped to `max_bytes`
// (up to KEYBOARD_MAX_INPUT - 1) on a whole UTF-8 character boundary.
// Color fields are initialized to white text on gray buttons.
// Returns NULL on allocation failure or when no keyboard layout is available.
KeyboardState* Keyboard_create(size_t max_bytes, const char* initial);

// Free a keyboard session and any fonts it opened. Safe on NULL.
void Keyboard_destroy(KeyboardState* state);

// Apply `action` to `state`.
// Returns KEYBOARD_ACTION_ENTER when confirmed, KEYBOARD_ACTION_CANCEL when
// cancelled, KEYBOARD_ACTION_HANDLED when handled, or KEYBOARD_ACTION_NOT_HANDLED.
KeyboardActionResult Keyboard_handleAction(KeyboardState* state, KeyboardAction action);

// Render the current keyboard state centered inside `surface`.
void Keyboard_render(KeyboardState* state, SDL_Surface* surface);

#ifdef __cplusplus
}
#endif

#endif // __KEYBOARD_H__
