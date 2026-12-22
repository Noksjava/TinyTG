#ifndef TINYTG_FRAME_STATS_H
#define TINYTG_FRAME_STATS_H

#include "app.h"

void frame_stats_init(App *app);
void frame_begin(App *app);
void frame_mark(App *app, FrameSegment segment);
void frame_finish(App *app);
void frame_keep(const App *app);
float frame_step(const App *app, float per_frame_factor);
float frame_scale(const App *app);
void draw_frame_overlay(App *app, float width, float height);

#endif
