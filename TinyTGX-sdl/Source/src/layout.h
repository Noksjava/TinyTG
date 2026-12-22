#ifndef TINYTG_LAYOUT_H
#define TINYTG_LAYOUT_H

#include "app.h"

ChatLayout compute_layout(const App *app, float width, float height);
ChatLayout current_layout(App *app);
float message_pad_x(const App *app);
float message_pad_y(const App *app);
void message_geometry(App *app, Message *message, const ChatLayout *layout, MessageGeometry *geometry);
float message_gap(const App *app);
size_t album_first(const App *app, size_t lead);
size_t album_lead(const App *app, size_t index);
bool album_hidden(const App *app, size_t index);
float unread_divider_height(App *app, size_t index);
void reveal_message_near_top(App *app, size_t index);
size_t focused_message_index(App *app);
void reveal_focused_message(App *app);
float chat_scroll_limit(App *app);
void scroll_chats(App *app, float delta);
void reveal_selected_chat(App *app);
void animate_chat_scroll(App *app);
void animate_message_scroll(App *app);
void scroll_to_bottom_smooth(App *app);
float distance_to_bottom(App *app);
float scroll_messages_by(App *app, float pixels);

#endif
