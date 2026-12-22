#ifndef TINYTG_ACTIONS_H
#define TINYTG_ACTIONS_H

#include "app.h"

void open_chat_by_id(App *app, int64_t chat_id);
void send_text_message(App *app);
size_t message_action_count(const App *app, const Message *message);
int message_action_at(const App *app, const Message *message, size_t row, const char **label);
void open_message_menu(App *app, int64_t message_id, float x, float y);
void execute_message_action(App *app, int action);
void resend_message(App *app, int64_t chat_id, int64_t message_id);
bool jump_back(App *app);
bool message_properties_response(App *app, const JsonValue *root, const char *type);
bool open_message_in_chat(App *app, int64_t chat_id, int64_t message_id);
void open_reply_target(App *app, const Message *message);
void viewer_step(App *app, int direction);
bool viewer_album_position(App *app, size_t *position, size_t *count);
void handle_link_response(App *app, const JsonValue *root, const char *type);
void open_external_link(App *app, const char *url);
void open_link(App *app, const char *url);
void jump_to_message(App *app, int64_t message_id, bool remember);
void execute_selected_message_action(App *app);
void confirm_delete_message(App *app);
void activate_message_media(App *app, Message *message);
void set_reaction(App *app, Message *message, const char *emoji, bool add);

void close_photo_viewer(App *app);
void viewer_zoom_by(App *app, float factor, float anchor_x, float anchor_y);
void viewer_zoom_center(App *app, float factor);
void viewer_reset(App *app);

#endif
