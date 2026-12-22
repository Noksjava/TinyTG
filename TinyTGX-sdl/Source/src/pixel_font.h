#ifndef TINYTG_PIXEL_FONT_H
#define TINYTG_PIXEL_FONT_H

#include <SDL3/SDL.h>

#include <stdbool.h>

enum { PIXEL_GLYPH_WIDTH = 5, PIXEL_GLYPH_HEIGHT = 7, PIXEL_TRACKING = 2 };

float pixel_text_width(const char *text, int scale);
float pixel_text_height(int scale);
bool pixel_text_supported(const char *text);
SDL_Surface *pixel_text_surface(const char *text, int scale, SDL_Color color);

#endif
