#ifndef __UI_VIEW_ROUNDED_RECT_HPP__
#define __UI_VIEW_ROUNDED_RECT_HPP__

#include <cstdint>

#include <SDL2/SDL.h>

/**
 * Fills `rect` of `surface` with `color` and rounds its corners to `radius`, with anti-aliased
 * edges. `color` is a packed color of the format of `surface`. The radius is at most half the
 * width and half the height, thus a radius of half the height or more gives a pill.
 */
void fillRoundedRect(SDL_Surface* surface, const SDL_Rect& rect, int radius, uint32_t color);

#endif
