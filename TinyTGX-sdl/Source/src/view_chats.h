#ifndef TINYTG_VIEW_CHATS_H
#define TINYTG_VIEW_CHATS_H

#include "app.h"

void draw_status_bar(App *app, const ChatLayout *layout);
void draw_footer(App *app, const ChatLayout *layout, const char *hints);
const char *footer_hints(const App *app);
bool focus_in_left(const App *app);
void draw_sidebar(App *app, const ChatLayout *layout);

#endif
