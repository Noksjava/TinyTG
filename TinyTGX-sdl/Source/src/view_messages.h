#ifndef TINYTG_VIEW_MESSAGES_H
#define TINYTG_VIEW_MESSAGES_H

#include "app.h"

void draw_messages(App *app, const ChatLayout *layout, Chat *active);
float header_buttons_draw(App *app, const ChatLayout *layout, Chat *active);
void draw_composer(App *app, const ChatLayout *layout);

#endif
