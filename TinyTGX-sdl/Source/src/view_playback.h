#ifndef TINYTG_VIEW_PLAYBACK_H
#define TINYTG_VIEW_PLAYBACK_H

#include "app.h"

void draw_pause_glyph(App *app, float x, float y, float size, SDL_Color color);
float now_playing_height(App *app);
void draw_now_playing(App *app, const Box *area);
void draw_video_player(App *app, float width, float height);

void draw_corner_close(App *app, const Box *area, HitKind kind);

#endif
