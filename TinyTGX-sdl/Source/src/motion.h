#ifndef TINYTG_MOTION_H
#define TINYTG_MOTION_H

#include "app.h"

/* Short animations in steps, to suit the pixel look. Reduced motion turns all of them off, and everything
   here then answers "finished", so drawing code needs no second path. */
bool motion_on(const App *app);
bool motion_full(const App *app); /* also the ones that cost drawing time */
float motion_progress(const App *app, uint64_t tick, uint64_t duration);
float motion_bounce(float progress); /* up and back down: 0, 1, 0 */

void motion_add(App *app, MotionKind kind, int64_t key, size_t index);
MotionItem *motion_find(App *app, MotionKind kind, int64_t key, size_t index);
float motion_item(App *app, MotionKind kind, int64_t key, size_t index); /* 1 when there is none */

void motion_new_message(App *app, int64_t message_id);
void motion_message_renamed(App *app, int64_t old_id, int64_t new_id);
void motion_message_removed(App *app, size_t index);
void motion_reactions(App *app, const Message *before, const Message *after);

/* A highlight that glides from row to row. It starts in place when it wasn't drawn in the last frame. */
float motion_slide(App *app, MotionSlide slide, int key, float target);

/* Everything drawn between the two calls belongs to one window. The first panel in it sets the window's box. */
void motion_window_begin(App *app, MotionWindowId id);
void motion_window_box(App *app, float x, float y, float width, float height);
void motion_window_end(App *app);

/* Shrinks what is drawn next around a point. clip is the clip rectangle in use, if any. */
void motion_scale(App *app, float center_x, float center_y, float scale, const SDL_Rect *clip);
void motion_unscale(App *app, const SDL_Rect *clip);

/* Raises a button under the pointer and pushes it in while it's held; returns the moved box. */
Box motion_button(App *app, float x, float y, float width, float height);
void motion_loading(App *app, const char *text, float x, float y, SDL_Color color);

void typing_update(App *app, const JsonValue *update);
void typing_stopped(App *app, int64_t chat_id, int64_t sender_id);
bool typing_in(const App *app, int64_t chat_id);
void draw_typing(App *app, float x, float y, float height);

#endif
