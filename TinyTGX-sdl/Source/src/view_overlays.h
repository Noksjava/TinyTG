#ifndef TINYTG_VIEW_OVERLAYS_H
#define TINYTG_VIEW_OVERLAYS_H

#include "app.h"

size_t search_visible_rows(App *app);
void draw_chat_ui(App *app, float width, float height);
void draw_message_reader(App *app, float width, float height);

void draw_photo_viewer(App *app, float width, float height);

#endif
