#ifndef TINYTG_UI_H
#define TINYTG_UI_H

#include "app.h"

void fill(App *app, float x, float y, float width, float height, SDL_Color color);
void frame(App *app, float x, float y, float width, float height, float thickness, SDL_Color color);
void boxed(App *app, float x, float y, float width, float height, SDL_Color surface);
void dotted_line(App *app, float x0, float x1, float y);
bool pointer_in(const App *app, float x, float y, float width, float height);
void add_hit(App *app, float x, float y, float width, float height, HitKind kind, int64_t value, size_t index);
void focus_outline(App *app, float x, float y, float width, float height);
void draw_focus(App *app, KeyboardFocus area, size_t index, float x, float y, float w, float h);
void shadowed_panel(App *app, float x, float y, float width, float height, SDL_Color surface, float offset);
float titlebar_height(const App *app);
/* Returns where the title ends. */
float draw_titlebar(App *app, float x, float y, float width, const char *title, bool highlight,
                          SDL_Texture *icon);
Box draw_window(App *app, float x, float y, float width, float height, const char *title,
                       bool highlight, float shadow);
void draw_button(App *app, float x, float y, float width, float height,
                        const char *label, SDL_Color color);
void format_bytes(int64_t bytes, char *out, size_t capacity);
void format_duration(int seconds, char *out, size_t capacity);
void format_clock(int64_t timestamp, char *out, size_t capacity);
void upper_copy(char *out, size_t capacity, const char *text);
void draw_identity_avatar(App *app, int64_t id, const char *name, int file_id, float x, float y, float size);
void draw_avatar(App *app, Chat *chat, float x, float y, float size);
void draw_magnifier(App *app, float x, float y);
void draw_gear(App *app, float cx, float cy);
void draw_bookmark_icon(App *app, float x, float y, float size);
void draw_archive_icon(App *app, float x, float y, float size);
void draw_paperclip(App *app, float cx, float cy);
void draw_badge(App *app, const char *label, float right, float y, bool inverted);

#endif
