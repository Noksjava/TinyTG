#ifndef TINYTG_TEXT_H
#define TINYTG_TEXT_H

#include "app.h"

void clear_text_textures(App *app);
float emoji_pixels(TTF_Font *font);
float rich_width(App *app, TTF_Font *font, const char *text, size_t length);
void clear_emoji_icons(App *app);
void draw_rich_span(App *app, TTF_Font *font, const char *text, size_t length, float x, float y, SDL_Color color);
float rich_layout(App *app, TTF_Font *font, const char *text, float max_width,
                         float x, float y, SDL_Color color, bool draw, float *out_width);
float styled_layout(App *app, TTF_Font *font, const char *text, float max_width,
                    float x, float y, SDL_Color color, bool draw, float *out_width, const TextStyle *style);
void draw_font_text(App *app, TTF_Font *font, const char *text, float x, float y, SDL_Color color);
void draw_text(App *app, const char *text, float x, float y, SDL_Color color);
void draw_small(App *app, const char *text, float x, float y, SDL_Color color);
float text_width(App *app, TTF_Font *font, const char *text);
void draw_fitted(App *app, TTF_Font *font, const char *text, float x, float y,
                        float max_width, SDL_Color color, bool small);
float font_line(TTF_Font *font);
int pixel_scale(const App *app);
float px(const App *app, float value);
float pixel_height(const App *app);
void draw_pixel(App *app, const char *text, float x, float y, SDL_Color color);
float pixel_width(App *app, const char *text);
void draw_pixel_fitted(App *app, const char *text, float x, float y, float max_width, SDL_Color color);
void close_fonts(App *app);
bool load_font(App *app);

#endif
